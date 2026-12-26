/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Map.h"
#include "MapHd.h"
#include "Camera.h"
#include "CollapsePilot.h"
#include "UnitSprite.h"
#include "ItemSprite.h"
#include "Pathfinding.h"
#include "TileEngine.h"
#include "Projectile.h"
#include "ProjectileFlyBState.h"
#include "Explosion.h"
#include "BattlescapeState.h"
#include "Particle.h"
#include "../Mod/Mod.h"
#include "../Engine/Action.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Timer.h"
#include "../Engine/Language.h"
#include "../Engine/Palette.h"
#include "../Engine/Game.h"
#include "../Engine/Screen.h"
#include "../Engine/HdTest.h"
#include "../Engine/HdBattleHud.h"
#include "../Engine/HdBlit.h"
#include "../Engine/HdCanvas.h"
#include "../Engine/HdFx.h"
#include "../Engine/HdGentle.h"
#include "../Engine/HdGpuWorld.h"
#include "../Engine/HdKillCam.h"
#include "../Engine/HdLab.h"
#include "../Engine/HdSmoke.h"
#include "../Engine/HdShots.h"
#include "../Engine/HdFire.h"
#include "../Engine/HdSprites.h"
#include "../Engine/HdTurn.h"
#include "../Engine/HdTurnGroups.h"
#include "../Engine/HdUi.h"
#include "../Engine/HdWorkers.h"
#include <chrono>
#include <climits>
#include <cmath>
#include <map>
#include <sstream>
#include <unordered_set>
#include "../Engine/FileMap.h"
#include "../Engine/ShaderDraw.h"
#include "../Engine/ShaderMove.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Ufopaedia/Ufopaedia.h"
#include "../Mod/RuleItem.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/MapDataSet.h"
#include "../Mod/MapData.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleEnviroEffects.h"
#include "BattlescapeMessage.h"
#include "AiProbe.h"
#include "../Savegame/SavedGame.h"
#include "../Interface/NumberText.h"
#include "../Interface/Text.h"
#include "../fmath.h"


/*
  1) Map origin is top corner.
  2) X axis goes downright. (width of the map)
  3) Y axis goes downleft. (length of the map
  4) Z axis goes up (height of the map)

           0,0
            /\
           /  \
        y+ \  / x+
            \/

  Compass directions

         W  /\  N
           /  \
           \  /
         S  \/  E

  Unit directions

         6  /\  0
           /  \
           \  /
         4  \/  2

  Big units parts

            /\
           /0 \
          /\  /\
         /2 \/1 \
         \  /\  /
          \/3 \/
           \  /
            \/
 */

namespace OpenXcom
{

namespace
{

/// HD render: the battle view zoom steps, percent (Ctrl + mouse wheel goes one step). The view shrinks at most
/// twice, so the bilinear scale of the canvas to the screen still takes every pixel of it in.
const int VIEW_ZOOMS[] = { 50, 59, 71, 84, 100, 119, 141, 168, 200 };
const int VIEW_ZOOM_COUNT = (int)(sizeof(VIEW_ZOOMS) / sizeof(VIEW_ZOOMS[0]));
const int VIEW_ZOOM_ONE = 4;
/// The zoom the player chose last: the next battle of this run of the game starts with it.
int lastViewZoomStep = VIEW_ZOOM_ONE;

/// The opacity of the explosion area's fill where the power is the strongest (60% transparent).
const int BLAST_ALPHA_MAX = 102;
/// The weakest fill, as a part of the strongest (where the power has almost run out): the edge stays visible.
const float BLAST_ALPHA_FLOOR = 0.25f;
/// The opacity steps the fill is drawn with (one cached diamond per step and colour).
const int BLAST_ALPHA_STEPS = 32;

const HdFrame &blastDiamond(Uint32 rgb, int alpha, int k)
{
	static std::map<unsigned long long, HdFrame> cache;
	const unsigned long long key = ((unsigned long long)rgb << 24) | ((unsigned long long)alpha << 8) | (unsigned long long)k;
	auto it = cache.find(key);
	if (it != cache.end())
	{
		return it->second;
	}
	HdFrame &f = cache[key];
	fillDiamond(f, rgb, alpha, k);
	return f;
}

/**
 * The collapse hint over the explosion area: the floor diamond of a tile in hazard stripes, yellow and black
 * along the diamond's edge direction. One cached frame per scale.
 */
const HdFrame &fallDiamond(int k)
{
	static std::map<int, HdFrame> cache;
	auto it = cache.find(k);
	if (it != cache.end())
	{
		return it->second;
	}
	HdFrame &f = cache[k];
	f.width = 32 * k;
	f.height = 16 * k;
	f.pixels.assign((size_t)f.width * f.height, 0);
	const double hw = 16.0 * k, hh = 8.0 * k;
	for (int y = 0; y < f.height; ++y)
	{
		for (int x = 0; x < f.width; ++x)
		{
			if (std::fabs(x + 0.5 - hw) / hw + std::fabs(y + 0.5 - hh) / hh < 1.0)
			{
				const bool yellow = ((x + 2 * y) / (6 * k)) % 2 == 0;
				f.pixels[(size_t)y * f.width + x] = yellow ? 0xB4FFC81Eu : 0x8C141414u;
			}
		}
	}
	f.generated = true;
	f.buildSpans();
	return f;
}

}

/**
 * Sets up a map with the specified size and position.
 * @param game Pointer to the core game.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 * @param visibleMapHeight Current visible map height.
 */
Map::Map(Game *game, int width, int height, int x, int y, int visibleMapHeight) : InteractiveSurface(width * hdScale(game), height * hdScale(game), x, y),
	_game(game), _isTFTD(false), _arrow(0), _anyIndicator(false), _isAltPressed(false), _isCtrlPressed(false),
	_k(hdScale(game)), _zoomStep(VIEW_ZOOM_ONE), _viewWidth(width * hdScale(game)), _viewHeight(height * hdScale(game)), _visibleBase(visibleMapHeight),
	_messageScratch(0), _messageOnCanvas(false), _canvas(0), _hdGroundVariants(Options::oxceHdGroundVariants), _hdTerrainAddress(Options::oxceHdTerrainAddress),
	_selectorX(0), _selectorY(0), _mouseX(0), _mouseY(0), _cursorType(CT_NORMAL), _cursorSize(1), _animFrame(0),
	_projectile(0), _followProjectile(true), _projectileInFOV(false), _explosionInFOV(false), _launch(false), _visibleMapHeight(visibleMapHeight * hdScale(game)),
	_unitDying(false), _smoothingEngaged(false), _flashScreen(false), _bgColor(15), _projectileSet(0), _showObstacles(false), _showInfoOnCursor(false)
{
	// TODO: extract to a better place later
	for (const auto& pair : Options::mods)
	{
		if (pair.second)
		{
			if (pair.first == "xcom2")
			{
				_isTFTD = true;
				break;
			}
		}
	}

	_iconHeight = _game->getMod()->getInterface("battlescape")->getElement("icons")->h;
	_iconWidth = _game->getMod()->getInterface("battlescape")->getElement("icons")->w;
	_messageColor = _game->getMod()->getInterface("battlescape")->getElement("messageWindows")->color;

	auto* itf = _game->getMod()->getInterface("battlescape")->getElement("thinkingProgressBar");
	_hostileBarColor = itf->color;
	_neutralBarColor = itf->color2;
	_borderBarColor = itf->border;

	PathPreview previewSetting = Options::battleNewPreviewPath;
	_smoothCamera = HdGentle::smoothCamera();
	if (Options::traceAI)
	{
		// turn everything on because we want to see the markers.
		previewSetting = PATH_ARROW_TU;
	}
	_previewSettingArrows = previewSetting & PATH_ARROWS;
	_previewSettingTu     = previewSetting & PATH_TU_COST;
	_previewSettingEnergy = previewSetting & PATH_ENERGY_COST;

	_save = _game->getSavedGame()->getSavedBattle();
	if ((int)(_game->getMod()->getLUTs()->size()) > _save->getDepth())
	{
		_transparencies = &_game->getMod()->getLUTs()->at(_save->getDepth());
	}
	else
	{
		const static std::vector<Uint8> dummy;
		_transparencies = &dummy;
	}

	// HD render: tile sprites are k times the original 32x40 (k comes from BLANKS.PCK, see Mod::getHdScale)
	_spriteWidth = BASE_SPRITE_WIDTH * _k;
	_spriteHeight = BASE_SPRITE_HEIGHT * _k;
	// HD render: the map surface, the camera and every screen offset below are in "world" pixels
	// (k times the base resolution); classic UI elements drawn into the map (message, texts,
	// markers) stay at base resolution and are scaled by HdBlit at blit time.
	// the hidden movement message is a classic UI element: base resolution, base coordinates
	_message = new BattlescapeMessage(320, (visibleMapHeight < 200)? visibleMapHeight : 200, 0, 0);
	_message->setX(_game->getScreen()->getDX());
	_message->setY((visibleMapHeight - _message->getHeight()) / 2);
	_message->setTextColor(_messageColor);
	_camera = new Camera(_spriteWidth, _spriteHeight, _save->getMapSizeX(), _save->getMapSizeY(), _save->getMapSizeZ(), this, visibleMapHeight * _k);
	_scrollMouseTimer = new Timer(SCROLL_INTERVAL);
	_scrollMouseTimer->onTimer((SurfaceHandler)&Map::scrollMouse);
	_scrollKeyTimer = new Timer(SCROLL_INTERVAL);
	_scrollKeyTimer->onTimer((SurfaceHandler)&Map::scrollKey);
	_camera->setScrollTimer(_scrollMouseTimer, _scrollKeyTimer);
	_obstacleTimer = new Timer(2500);
	_obstacleTimer->stop();
	_obstacleTimer->onTimer((SurfaceHandler)&Map::disableObstacles);

	_numUnitMarker = 0;
	clearUnitMarkers();

	_showInfoOnCursor = (Options::oxceShowAccuracyOnCrosshair == 1 && Options::battleUFOExtenderAccuracy) || Options::oxceShowAccuracyOnCrosshair == 2;
	_txtAccuracy = new Text(44, 18, 0, 0);
	_txtAccuracy->setSmall();
	_txtAccuracy->setPalette(_game->getScreen()->getPalette());
	_txtAccuracy->setHighContrast(true);
	_txtAccuracy->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_txtUnitMark = new Text(160, 9, 0, 0);
	_txtUnitMark->setSmall();
	_txtUnitMark->setPalette(_game->getScreen()->getPalette());
	_txtUnitMark->setHighContrast(true);
	_txtUnitMark->setAlign(ALIGN_CENTER);
	_txtUnitMark->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_txtSkillBonus = new Text(32, 9, 0, 0);
	_txtSkillBonus->setSmall();
	_txtSkillBonus->setPalette(_game->getScreen()->getPalette());
	_txtSkillBonus->setHighContrast(true);
	_txtSkillBonus->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_cacheActiveWeaponUfopediaArticleUnlocked = -1;
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;

	_nightVisionOn = false;
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_nightVisionOn = _game->getSavedGame()->getToggleNightVision();
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_nightVisionOn = _save->getToggleNightVision();
	}

	_debugVisionMode = 0;
	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_debugVisionMode = _game->getSavedGame()->getToggleBrightness();
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_debugVisionMode = _save->getToggleBrightness();
	}

	_save->setToggleNightVisionTemp(false);
	_save->setToggleNightVisionColorTemp(0);
	_save->setToggleBrightnessTemp(_debugVisionMode);

	_fadeShade = 16;
	_nvColor = 0;
	_fadeTimer = new Timer(FADE_INTERVAL);
	_fadeTimer->onTimer((SurfaceHandler)&Map::fadeShade);
	_fadeTimer->start();

	auto* enviro = _save->getEnviroEffects();
	if (enviro)
	{
		_bgColor = enviro->getMapBackgroundColor();
	}

	// the k-times copies: these are drawn into the map canvas like a sprite, so that a mod
	// shipping hd/UI/<name>.png gets a real HD icon instead of a nearest-scaled 16x16 one,
	// and one shipping hd/UI/anim/<name>/<i>.png gets it animated
	_stunIndicator = _game->getMod()->getHdSurfaceFrames("FloorStunIndicator", false);
	_woundIndicator = _game->getMod()->getHdSurfaceFrames("FloorWoundIndicator", false);
	_burnIndicator = _game->getMod()->getHdSurfaceFrames("FloorBurnIndicator", false);
	_shockIndicator = _game->getMod()->getHdSurfaceFrames("FloorShockIndicator", false);
	_anyIndicator = !_stunIndicator.empty() || !_woundIndicator.empty() || !_burnIndicator.empty() || !_shockIndicator.empty();

	if (enviro)
	{
		if (!enviro->getMapShockIndicator().empty())
		{
			_shockIndicator = _game->getMod()->getHdSurfaceFrames(enviro->getMapShockIndicator(), false);
		}
	}

	_vaporParticlesInit.resize(_camera->getMapSizeY() * _camera->getMapSizeX());
	_vaporParticles.resize(_camera->getMapSizeY() * _camera->getMapSizeX());

	// HD render: the battle view zoom the player chose last (OXCE_HD_VIEW_ZOOM=<percent>: the nearest step,
	// for the headless checks); the 8-bit display has none
	if (_game->getScreen()->isLayered())
	{
		_zoomStep = lastViewZoomStep;
		if (const char *zoom = getenv("OXCE_HD_VIEW_ZOOM"))
		{
			const int percent = atoi(zoom);
			for (int i = 0; i < VIEW_ZOOM_COUNT; ++i)
			{
				if (std::abs(VIEW_ZOOMS[i] - percent) < std::abs(VIEW_ZOOMS[_zoomStep] - percent))
				{
					_zoomStep = i;
				}
			}
		}
	}

	// HD render: every drawing call goes through the canvas - the true-color one when the
	// display is 32-bit (the world layer takes it as is), else the classic 8-bit surface
	createCanvas();
	if (_zoomStep != VIEW_ZOOM_ONE)
	{
		_camera->resize();
		Log(LOG_INFO) << "HD view zoom: " << VIEW_ZOOMS[_zoomStep] << "% (view " << _viewWidth << "x" << _viewHeight << ")";
	}
	HdKillCam::clear();
}

/**
 * Name of the canvas type the map draws on.
 */
const char *Map::getCanvasName() const
{
	return _canvas ? _canvas->getName() : "none";
}

/**
 * (Re)creates the drawing canvas for the current map size and display mode.
 */
void Map::createCanvas()
{
	delete _canvas;
	delete _messageCanvas;
	_messageCanvas = nullptr;
	_hiddenFrozen = false;
	if (_game->getScreen()->isLayered())
	{
		updateViewSize();
		_canvas = new Canvas32(_viewWidth, _viewHeight, _k);
		_canvas->setPalette(getPalette(), 0, 256);
		_canvas->setHdMode(Options::oxceHdMode);
		_canvas->setGroundSeed(groundSeed());
		_canvas->setWallField(_hdTerrainAddress ? &_wallField : nullptr);
	}
	else
	{
		_zoomStep = VIEW_ZOOM_ONE;
		updateViewSize();
		_canvas = new Canvas8(this);
	}
}

/**
 * HD render: the view size for the map's size and the battle view zoom - the map's size divided by
 * the zoom, whole base pixels; at 100 % exactly the map's size.
 */
void Map::updateViewSize()
{
	const int percent = VIEW_ZOOMS[_zoomStep];
	auto view = [&](int world) { return percent == 100 ? world : (int)std::lround(world / _k * 100.0 / percent) * _k; };
	_viewWidth = view(getWidth());
	_viewHeight = view(getHeight());
	_visibleMapHeight = _viewHeight == getHeight() ? _visibleBase * _k : (int)std::lround(_visibleBase * (double)_viewHeight / getHeight()) * _k;
}

/**
 * HD render: changes the battle view zoom by `steps` of the zoom table. The canvas takes the new view
 * size (its caches stay), the camera counts in it, and the map moves so that the place under the mouse
 * stays under it. The game sees nothing of it: the tiles, the units and the turn are as they were.
 * @param steps Steps to go, positive to zoom in.
 * @return false where the zoom is not available (the 8-bit display).
 */
bool Map::zoomView(int steps)
{
	Canvas32 *canvas32 = dynamic_cast<Canvas32*>(_canvas);
	if (!canvas32)
	{
		return false;
	}
	const int step = Clamp(_zoomStep + steps, 0, VIEW_ZOOM_COUNT - 1);
	if (step == _zoomStep)
	{
		return true;
	}
	// the view point under the mouse before and after: the camera moves by their difference
	const int oldX = (int)((long long)_mouseX * _viewWidth / getWidth());
	const int oldY = (int)((long long)_mouseY * _viewHeight / getHeight());
	_zoomStep = step;
	lastViewZoomStep = step;
	updateViewSize();
	canvas32->resize(_viewWidth, _viewHeight);
	delete _messageCanvas;
	_messageCanvas = nullptr;
	_camera->resize();
	const int newX = (int)((long long)_mouseX * _viewWidth / getWidth());
	const int newY = (int)((long long)_mouseY * _viewHeight / getHeight());
	_camera->scrollXY((newX - oldX) / _k * _k, (newY - oldY) / _k * _k, true);
	Log(LOG_INFO) << "HD view zoom: " << VIEW_ZOOMS[_zoomStep] << "% (view " << _viewWidth << "x" << _viewHeight << ")";
	return true;
}

/**
 * HD render: the battle view zoom, percent.
 */
int Map::getViewZoomPercent() const
{
	return VIEW_ZOOMS[_zoomStep];
}

/**
 * HD render: the seed of the ground variant pattern - a hash of the battle's
 * map blocks and size, so a battle keeps its look after a save and a load and
 * another battle on the same terrain gets other patches.
 */
Uint32 Map::groundSeed() const
{
	Uint32 h = 2166136261u;
	auto mix = [&h](const std::string &s)
	{
		for (unsigned char c : s)
		{
			h = (h ^ c) * 16777619u;
		}
		h = (h ^ 0xFF) * 16777619u;
	};
	mix(std::to_string(_save->getMapSizeX()) + "x" + std::to_string(_save->getMapSizeY()) + "x" + std::to_string(_save->getMapSizeZ()));
	for (const auto &column : _save->getFlattenedMapBlockNames())
	{
		for (const auto &name : column)
		{
			mix(name);
		}
	}
	return h;
}

/**
 * Selects how the true-color canvas draws palette sprites (HdMode) and redraws.
 * @param mode HD_MODE_NEAREST, HD_MODE_PACKS or HD_MODE_SMOOTH.
 */
void Map::setHdMode(int mode)
{
	if (_canvas)
	{
		_canvas->setHdMode(mode);
		_hiddenFrozen = false;
		_redraw = true;
	}
}

/**
 * The mode the canvas draws palette sprites with (HD_MODE_NEAREST on the classic canvas).
 */
int Map::getHdMode() const
{
	return _canvas ? _canvas->getHdMode() : 0;
}

/**
 * HD render scale factor: how many times bigger than the original 32x40 the tile
 * sprites are (read from BLANKS.PCK frame 0). 1 = original resolution.
 * @param game Pointer to the core game.
 * @return k >= 1.
 */
int Map::hdScale(Game *game)
{
	return game->getMod()->getHdScale();
}

/**
 * Speed of the fire or smoke animation at a step of its pace option.
 * @param pace Step of oxceHdFirePace / oxceHdSmokePace, clamped to 0..HD_ENVI_PACES - 1.
 * @return Percent of the stock speed: 0 stock, every next step slower.
 */
int Map::hdEnviPercent(int pace)
{
	static const int Percent[HD_ENVI_PACES] = { 100, 75, 50, 35, 25 };
	return Percent[Clamp(pace, 0, HD_ENVI_PACES - 1)];
}

/**
 * The clock a burning or smoking tile animates by in the HD modes. Every tile starts at its
 * own point of the loop and runs at its own pace (85..115 percent of the option's speed), so
 * neighbouring fires and clouds drift apart and never move in step. The tile's share comes
 * from a hash of its position, not from RNG: the picture only, the rolls of the game stay the same.
 * @param animFrame The battle animation frame (SavedBattleGame::getAnimFrame, 100 ms ticks).
 * @param pos Position of the tile.
 * @param pace Step of the pace option (hdEnviPercent).
 * @return Ticks: the frame of a 4-frame loop is clock / 2 % 4, its in-between picture clock % 2.
 */
int Map::hdEnviClock(int animFrame, Position pos, int pace)
{
	Uint32 h = (Uint32)pos.x * 73856093u ^ (Uint32)pos.y * 19349663u ^ (Uint32)pos.z * 83492791u;
	h ^= h >> 13;
	h *= 0x5bd1e995u;
	h ^= h >> 15;
	const Sint64 rate = (Sint64)hdEnviPercent(pace) * (85 + (int)(h % 31));   // percent of percent
	return (int)((Sint64)animFrame * rate / 10000) + (int)((h >> 8) % 64);
}

/**
 * Deletes the map.
 */
Map::~Map()
{
	HdWeather::silence();
	if (!_hdAoFrames.empty())
	{
		Log(LOG_INFO) << "HD floor AO: " << _hdAoFrames.size() << " looks for this battle, grids and frames made in " << _hdAoBuildMs << " ms";
	}
	if (HdSmoke::bakeMs())
	{
		Log(LOG_INFO) << "HD volume smoke: puff banks baked in " << HdSmoke::bakeMs() << " ms (this run)";
	}
	if (HdFire::bakeMs())
	{
		Log(LOG_INFO) << "HD fire tongues: tongue banks baked in " << HdFire::bakeMs() << " ms (this run)";
	}
	delete _scrollMouseTimer;
	delete _scrollKeyTimer;
	delete _fadeTimer;
	delete _obstacleTimer;
	delete _arrow;
	delete _message;
	delete _messageScratch;
	delete _canvas;
	delete _messageCanvas;
	delete _turn;
	delete _turnGroups;
	delete _camera;
	delete _txtAccuracy;
	delete _txtSkillBonus;
	delete _numUnitMarker;
	delete _txtUnitMark;
	for (auto *arrow : _gentleArrow)
	{
		delete arrow;
	}
	for (auto &loose : _looseHits)
	{
		delete loose.explosion;
	}
}

/**
 * Initializes the map.
 */
void Map::init()
{
	// load the tiny arrow into a surface
	int f = Palette::blockOffset(1); // yellow
	int b = 15; // black
	int pixels[81] = { 0, 0, b, b, b, b, b, 0, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   b, b, b, f, f, f, b, b, b,
					   b, f, f, f, f, f, f, f, b,
					   0, b, f, f, f, f, f, b, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   0, 0, 0, b, f, b, 0, 0, 0,
					   0, 0, 0, 0, b, 0, 0, 0, 0 };

	_arrow = new Surface(9, 9);
	_arrow->setPalette(this->getPalette());
	_arrow->lock();
	for (int y = 0; y < 9;++y)
		for (int x = 0; x < 9; ++x)
			_arrow->setPixel(x, y, pixels[x+(y*9)]);
	_arrow->unlock();

	// number drawn above the units that the selected unit sees directly
	delete _numUnitMarker;
	_numUnitMarker = new NumberText(16, 10, 0, 0);
	_numUnitMarker->setPalette(this->getPalette());
	_numUnitMarker->setBordered(true);

	_projectile = 0;
	if (_save->getDepth() == 0)
	{
		_projectileSet = _game->getMod()->getHdSurfaceSet("Projectiles");
	}
	else
	{
		_projectileSet = _game->getMod()->getHdSurfaceSet("UnderwaterProjectiles");
	}
}

/**
 * Clears all on-map markers of the visible unit indicators.
 */
void Map::clearUnitMarkers()
{
	for (int i = 0; i < UNIT_MARKER_MAX; ++i)
	{
		_unitMarkerUnit[i] = 0;
		_unitMarkerColor[i] = 0;
	}
}

/**
 * Sets an on-map marker for one visible unit indicator.
 * @param index Index of the indicator (0-based); the number drawn is index+1.
 * @param unit Unit to mark, 0 to clear the slot.
 * @param color Color of the number.
 */
void Map::setUnitMarker(int index, const BattleUnit *unit, Uint8 color)
{
	if (index < 0 || index >= UNIT_MARKER_MAX)
	{
		return;
	}
	_unitMarkerUnit[index] = unit;
	_unitMarkerColor[index] = color;
}

/**
 * Keeps the animation timers running.
 */
void Map::think()
{
	_scrollMouseTimer->think(0, this);
	_scrollKeyTimer->think(0, this);
	_fadeTimer->think(0, this);
	_obstacleTimer->think(0, this);
	// HD render: a running muzzle flash needs every frame, not only the game's ticks
	if (Options::oxceHdFx && _canvas->getHdMode() != HD_MODE_NEAREST && HdFx::active(SDL_GetTicks()))
	{
		_redraw = true;
	}
	// HD render (Options::oxceHdWeather): the falling weather moves at about 30 frames a second; when a frame with it costs
	// more than 10 ms (a slow processor), fewer, down to 15 a second, so that it keeps to a third of the time
	const Uint32 weatherStep = (Uint32)std::max(33.0, std::min(66.0, _hdWeatherCostMs / 0.3));
	{
		static Uint32 toldStep = 33;
		if (_hdWeatherFrameOn && (weatherStep >= toldStep + 8 || weatherStep + 8 <= toldStep))
		{
			toldStep = weatherStep;
			Log(LOG_INFO) << "HD weather: moves every " << weatherStep << " ms (a frame with it " << (int)std::lround(_hdWeatherCostMs) << " ms)";
		}
	}
	if (_hdWeatherFrameOn && !HdWeather::still(_hdWeatherKind) && SDL_GetTicks() - _hdWeatherLastDraw >= weatherStep)
	{
		_redraw = true;
	}
	// HD render (Options::oxceHdWeatherSound): the weather's sound goes on whether the picture is drawn or not
	hdWeatherHear();
	// a collapse shaking the picture needs every frame until it is still again
	if (_shakeMs && SDL_GetTicks() - _shakeStart <= _shakeMs)
	{
		_redraw = true;
	}
	// loose hits: each sprite goes on at its own frame time, whatever battle state runs now
	if (!_looseHits.empty())
	{
		const Uint32 now = SDL_GetTicks();
		for (auto loose = _looseHits.begin(); loose != _looseHits.end();)
		{
			bool alive = true;
			while (alive && (Sint32)(now - loose->next) >= 0)
			{
				alive = loose->explosion->animate();
				loose->next += loose->frameMs;
				_redraw = true;
			}
			if (alive)
			{
				++loose;
			}
			else
			{
				delete loose->explosion;
				loose = _looseHits.erase(loose);
			}
		}
	}
}

/**
 * Draws the whole map, part by part.
 */
void Map::draw()
{
	if (!_redraw || AiProbe::fast())
	{
		return;
	}

	// normally we'd call for a Surface::draw();
	// but we don't want to clear the background with colour 0, which is transparent (aka black)
	// we use colour 15 because that actually corresponds to the colour we DO want in all variations of the xcom and tftd palettes.
	// Note: un-hardcoded the color from 15 to ruleset value, default 15
	_redraw = false;
	// HD lab: the battle map turned to another side (Engine/HdLab.h), as the options or the keys left it
	_camera->setRotation(HdLab::mapRotation());
	const auto drawStart = std::chrono::steady_clock::now();
	// HD light: smooth colored light only on the true-color canvas in the HD modes
	_hdLightOn = Options::oxceHdLight && _canvas->getHdMode() != HD_MODE_NEAREST;
	if (_hdLightOn)
	{
		_hdShadeCache.assign((size_t)_save->getMapSizeXYZ(), (Sint8)-1);
		_hdTintCache.assign((size_t)_save->getMapSizeXYZ() * 3, -1.0f);
	}
	_canvas->setLight(nullptr);

	Tile *t;

	_projectileInFOV = _save->getDebugMode();
	if (_projectile)
	{
		t = _save->getTile(_projectile->getPosition(0).toTile());
		if (_save->getSide() == FACTION_PLAYER || (t && t->getVisible()))
		{
			_projectileInFOV = true;
		}
	}
	_explosionInFOV = _save->getDebugMode();

	Explosion* hitExplosion = nullptr;
	const int traceProjectiles = HdGentle::traceProjectiles();
	const bool ignoreAllButAlliesHits = traceProjectiles == 3 || traceProjectiles == 4;
	const bool keepCameraOnShooter = traceProjectiles == 4;
	const bool unitVisible = _save->getSelectedUnit() && _save->getSelectedUnit()->getVisible();
	const bool unitEnemy = _save->getSide() == FACTION_HOSTILE;

	if (!_explosions.empty())
	{
		for (auto* explosion : _explosions)
		{
			if (explosion->isBig())
			{
				_explosionInFOV = true;
				break;
			}
			t = _save->getTile(explosion->getPosition().toTile());
			if (t && t->getVisible())
			{
				_explosionInFOV = true;

				auto* unit = t->getOverlappingUnit(_save);
				if (ignoreAllButAlliesHits && unit && unit->getVisible() && (unit->getFaction() == UnitFaction::FACTION_PLAYER || unit->getFaction() == UnitFaction::FACTION_NEUTRAL))
				{
					hitExplosion = explosion;
					if (!keepCameraOnShooter)
					{
						_camera->centerOnPosition(t->getPosition(), true);
					}
				}

				break;
			}
		}
	}
	// loose hits show wherever they are in view, but do not pull the camera: the next shot is already on its way
	for (const auto &loose : _looseHits)
	{
		t = _save->getTile(loose.explosion->getPosition().toTile());
		if (t && t->getVisible())
		{
			_explosionInFOV = true;
			break;
		}
	}

	const bool shown = (_save->getSelectedUnit() && _save->getSelectedUnit()->getVisible())
		|| _unitDying
		|| ownShotShown()
		|| _save->getSide() == FACTION_PLAYER
		|| _save->getDebugMode()
		|| (_projectileInFOV && (!ignoreAllButAlliesHits || (unitVisible && !unitEnemy)))
		|| (_explosionInFOV && (!ignoreAllButAlliesHits || ((unitVisible && !unitEnemy) || hitExplosion)));
	const bool hiddenMap = !shown && Options::oxceHdHiddenMap && Options::oxceHdEnemyTurn != 1 && _hiddenViewValid;
	if (hiddenMap && _hiddenFrozen && !_hdTestFrozen && !hiddenPictureMayAnimate())
	{
		// XP-000326: an unseen enemy's turn keeps the one picture drawn when it began: a door opened or smoke blown
		// on a tile the player discovered but does not see is not shown before the player sees it again
		// (XP-000097: while nothing of that kind has changed, the picture goes on animating: smoke, fire, lamps)
		return;
	}
	_hdLabels.clear();
	_hdLabelsOn = hdLabelsWanted();
	if (Options::oxceHdBackdrop && !hdVacuum())
	{
		// the backdrop beyond the map's edge as a gradient around the environment's colour (a palette canvas: flat as ever)
		// (the ground's line of the mod's table hd/backdrop.txt, when there is one, in place of the environment's color);
		// in vacuum the void stays the flat color of the environment: no haze where there is no air (XP-000317)
		_canvas->fillBackdrop(Palette::blockOffset(0) + _bgColor, hdBackdropRgb());
	}
	else
	{
		_canvas->fill(Palette::blockOffset(0) + _bgColor);
	}
	if (shown)
	{
		_hiddenFrozen = false;
		_camera->beginShown();
		// a collapse shakes the picture: the camera is moved for this frame only, its own moves of the frame are kept
		const Position shook = shakeOffset(SDL_GetTicks());
		if (shook.x || shook.y)
			_camera->setMapOffset(_camera->getMapOffset() + shook);
		drawTerrain(_canvas);
		if (shook.x || shook.y)
			_camera->setMapOffset(_camera->getMapOffset() - shook);
		_hiddenViewOffset = _camera->getMapOffset();
		_hiddenViewValid = true;
		_camera->endShown();
		_messageOnCanvas = false;
		_messageApart = false;
	}
	else if (hiddenMap)
	{
		// an unseen enemy's turn: the map from where the player last saw it; the camera's own moves (a walking
		// unit's level, a followed shot, centring on the next unit) are not shown and the camera keeps them;
		// no tile cursor, the mouse points at nothing the player can act on
		if (!_hiddenFrozen && hdAnimWanted())
		{
			// the picture freezes now: what it shows is the reference the animating frames are compared with
			_hiddenSig = hiddenSignature();
			_hiddenAnimTick = _animTicks;
		}
		const Position real = _camera->getMapOffset();
		const CursorType cursor = _cursorType;
		_camera->setMapOffset(_hiddenViewOffset);
		_cursorType = CT_NONE;
		drawTerrain(_canvas);
		_cursorType = cursor;
		_camera->setMapOffset(real);
		_hiddenFrozen = true;
		_messageOnCanvas = false;
		_messageApart = false;
	}
	else
	{
		_hiddenFrozen = false;
		// the message is laid out on the screen: while the view is zoomed it goes to a canvas of the map's own size
		_messageApart = _viewWidth != getWidth() || _viewHeight != getHeight();
		if (_messageApart && !_messageCanvas)
		{
			_messageCanvas = new Canvas32(getWidth(), getHeight(), _k);
			_messageCanvas->setPalette(getPalette(), 0, 256);
			_messageCanvas->setHdMode(_canvas->getHdMode());
		}
		if (_messageApart)
		{
			_messageCanvas->fill(Palette::blockOffset(0) + _bgColor);
		}
		blitMessage(_messageApart ? _messageCanvas : _canvas);
		_messageOnCanvas = true;
	}
	// the true-color canvas records the frame and draws it on all cores now
	_canvas->setLight(nullptr);
	if (HdDrawStats::on)
	{
		HdDrawStats::frame.recordUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - drawStart).count();
	}
	_canvas->flush();
	_lastDrawMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - drawStart).count();
	if (_hdWeatherFrameOn)
	{
		// one slow frame (the twisters baked, a level changed) moves the mean a little, a slow machine moves it for good
		_hdWeatherCostMs = _hdWeatherCostMs > 0 ? 0.85 * _hdWeatherCostMs + 0.15 * _lastDrawMs : _lastDrawMs;
	}
	if (_camera->isGliding())
	{
		_redraw = true; // gentle mode: the picture is on its way, every frame until it is there
	}

	if (_hdTestFrozen)
	{
		// HD render test: this frame was drawn in the frozen state, capture it and thaw
		if (!_hdTestMapDumpPath.empty())
		{
			_canvas->saveDump(_hdTestMapDumpPath);
			_hdTestMapDumpPath.clear();
		}
		_cursorType = _hdTestSavedCursorType;
		_cursorSize = _hdTestSavedCursorSize;
		for (auto& tileParticles : _vaporParticles)
		{
			tileParticles.clear(); // the fixed test cloud is not the game's
		}
		_hdTestFrozen = false;
		_redraw = true;
	}
}

/**
 * The tint (color and opacity) of a vapor particle, for the true-color canvas.
 */
SDL_Color Map::vaporTint(const Particle &p) const
{
	const auto &tints = _game->getMod()->getTransparencies();
	SDL_Color none = { 0, 0, 0, 0 };
	if (p.getColor() == Particle::PlainSmokeColor)
	{
		return p.getOpacity() < Mod::TransparenciesOpacityLevels ? plainSmokeTints()[p.getOpacity()] : none;
	}
	if (p.getColor() < tints.size() && p.getOpacity() < Mod::TransparenciesOpacityLevels)
	{
		return tints[p.getColor()][p.getOpacity()];
	}
	return none;
}

/**
 * The tint of a vapor particle for the HD soft puff: the same tables as vaporTint, but the opacity level is not
 * a step. The classic level L shows for a remaining life of 10L - 7 .. 10L + 2, so the continuous level is
 * (life + 2.5) / 10 and the tint is interpolated between the two tables around it; the last ticks fade into
 * nothing. The particle's life and its tables are the mod's, nothing of the mechanics is touched.
 */
SDL_Color Map::vaporTintSoft(const Particle &p) const
{
	const auto &tints = _game->getMod()->getTransparencies();
	SDL_Color none = { 0, 0, 0, 255 };
	const bool plain = p.getColor() == Particle::PlainSmokeColor;
	if (!plain && p.getColor() >= tints.size())
	{
		return none;
	}
	const auto &levels = plain ? plainSmokeTints() : tints[p.getColor()];
	const int life = p.getOpacityRaw();
	const int u = std::max(0, std::min((Mod::TransparenciesOpacityLevels - 1) * 100, (life * 10 + 25))); // level * 100
	const int lo = u / 100, hi = std::min(lo + 1, Mod::TransparenciesOpacityLevels - 1), frac = u % 100;
	const int fade = std::min(4, life); // 1..4 of 4: the last ticks dissolve
	auto mix = [&](int a, int b) { return (a * (100 - frac) + b * frac) / 100; };
	const SDL_Color &l = levels[lo], &h = levels[hi];
	SDL_Color out;
	out.r = (Uint8)(mix(l.r, h.r) * fade / 4);
	out.g = (Uint8)(mix(l.g, h.g) * fade / 4);
	out.b = (Uint8)(mix(l.b, h.b) * fade / 4);
	out.unused = (Uint8)(255 - (255 - mix(l.unused, h.unused)) * fade / 4);
	return out;
}

/**
 * The plain grey smoke of a bullet or a rocket with no vapor in the ruleset (Options::oxceHdPlainSmoke, XP-000301): the four
 * opacity levels, made by the rule the mod's own "R, G, B, opacity" tints follow (Mod.cpp, transparencyLUTs) for the grey
 * 7, 7, 7 with opacity 8 - the neutral cousin of the smoke tint of the Piratez table. A mod's table numbers differ from mod
 * to mod, this one is the engine's own, so it works in any mod and in the original game.
 */
const std::array<SDL_Color, 4> &Map::plainSmokeTints()
{
	static_assert(Mod::TransparenciesOpacityLevels == 4, "the plain smoke has four opacity levels");
	static const std::array<SDL_Color, 4> tints = []
	{
		std::array<SDL_Color, 4> t;
		for (int level = 0; level < 4; ++level)
		{
			const int op = std::min((level + 1) * 8, 64);
			const float co = 1.0f - (op / 64.0f) * (op / 64.0f);
			SDL_Color c;
			c.r = c.g = c.b = (Uint8)std::min(255, 7 * op);
			c.unused = (Uint8)(255 * co);
			t[level] = c;
		}
		return t;
	}();
	return tints;
}

/**
 * Builds the palette table of the plain grey smoke (4 levels x 256 colours) from the palette the map shows, the way
 * Mod::createTransparencyLUT does it for the mod's tints: the nearest palette colour to the tinted one.
 * @return false if the map has no palette yet.
 */
bool Map::buildPlainSmokeLut()
{
	if (!_plainSmokeLut.empty())
	{
		return true;
	}
	const SDL_Color *pal = getPalette();
	if (!pal)
	{
		return false;
	}
	std::vector<Uint8> lut;
	lut.reserve(4 * Mod::TransparenciesPaletteColors);
	for (const SDL_Color &tint : plainSmokeTints())
	{
		for (int current = 0; current < Mod::TransparenciesPaletteColors; ++current)
		{
			const int r = std::min(255, (pal[current].r * tint.unused / 255) + tint.r);
			const int g = std::min(255, (pal[current].g * tint.unused / 255) + tint.g);
			const int b = std::min(255, (pal[current].b * tint.unused / 255) + tint.b);
			Uint8 closest = current;
			int lowest = INT_MAX;
			if (current != 0)
			{
				for (int comparator = 1; comparator < Mod::TransparenciesPaletteColors; ++comparator)
				{
					const int d = (r - pal[comparator].r) * (r - pal[comparator].r) + (g - pal[comparator].g) * (g - pal[comparator].g)
						+ (b - pal[comparator].b) * (b - pal[comparator].b);
					if (d < lowest)
					{
						closest = comparator;
						lowest = d;
					}
				}
			}
			lut.push_back(closest);
		}
	}
	_plainSmokeLut = std::move(lut);
	return true;
}

/**
 * The palette table (256 entries) of a vapor particle at its opacity level: the mod's table of its colour, or the plain
 * grey smoke's own.
 */
const Uint8 *Map::vaporLut(const Particle &p) const
{
	if (p.getColor() == Particle::PlainSmokeColor)
	{
		return _plainSmokeLut.data() + p.getOpacity() * Mod::TransparenciesPaletteColors;
	}
	return _transparencies->data()
		+ (p.getColor() * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
		+ (p.getOpacity() * Mod::TransparenciesPaletteColors);
}

/**
 * HD light: the drawing shade of a tile, computed once per frame.
 */
int Map::hdShadeOf(Tile *tile)
{
	const size_t index = (size_t)(tile - _save->getTile(0));
	if (index < _hdShadeCache.size() && _hdShadeCache[index] >= 0)
	{
		return _hdShadeCache[index];
	}
	const int shade = tile->isDiscovered(O_FLOOR) ? reShade(tile) : 16;
	if (index < _hdShadeCache.size())
	{
		_hdShadeCache[index] = (Sint8)shade;
	}
	return shade;
}

/**
 * Draws the hidden movement message into the map surface. The message is a
 * classic base-resolution UI element (window, texts, progress bar blitted at
 * their base coordinates), so it is rendered into a base-resolution scratch
 * surface first and then scaled by k into the map.
 */
void Map::blitMessage(HdCanvas *target)
{
	const int baseW = getWidth() / _k;
	const int baseH = getHeight() / _k;
	if (!_messageScratch || _messageScratch->getWidth() != baseW || _messageScratch->getHeight() != baseH)
	{
		delete _messageScratch;
		_messageScratch = new Surface(baseW, baseH);
		// the message is blitted into the scratch as 8-bit pixels, and SDL translates those by
		// palette: a fresh surface has an all-black one, every colour finds index 0 as its nearest
		// entry, and the whole hidden movement screen comes out transparent - a black screen with
		// no picture, no text and no thinking bar
		if (_message->getPalette())
		{
			_messageScratch->setPalette(_message->getPalette());
		}
	}
	_messageScratch->clear();
	_message->blit(_messageScratch->getSurface());
	target->blitClassic(_messageScratch, 0, 0, _k);
}

/**
 * Blits the map surface. When the screen output is layered (32-bit display),
 * the map is the content of the world layer and never touches the classic
 * 8-bit layer, which keeps UI drawn on top exactly as before; otherwise this
 * is a plain surface blit into the screen buffer.
 * @param surface Screen buffer (used only in the non-layered case).
 */
void Map::blit(SDL_Surface *surface)
{
	Screen *screen = _game->getScreen();
	if (!screen->isLayered())
	{
		Surface::blit(surface);
		return;
	}
	if (_visible && !_hidden)
	{
		// the labels switch between baked and drawn on top with the interface options: the canvas follows
		if (hdLabelsWanted() != _hdLabelsOn)
		{
			_redraw = true;
		}
		if (_redraw)
		{
			draw();
		}
		SDL_Surface *world = screen->getWorldSurface();
		const int k = screen->getWorldScale();
		bool zoomed = false;
		// the hidden movement message of a zoomed view has its own canvas, the map's size
		HdCanvas *shown = _messageOnCanvas && _messageApart && _messageCanvas ? _messageCanvas : _canvas;
		// the battle view zoom: the canvas is the view, the map's size divided by the zoom, and is scaled to the map
		const bool viewScaled = shown == _canvas && (_viewWidth != getWidth() || _viewHeight != getHeight());
		// the canvas is already k times the base resolution (see _spriteWidth), so only its origin scales;
		// a true-color canvas copies straight into the world (rows in parallel), a palette one is converted by SDL
		if (Canvas32 *canvas32 = dynamic_cast<Canvas32*>(shown))
		{
			// an HD test dump compares the frame drawn now: the video card's canvas comes back at once, not a frame late
			if (screen->hasHdTestDumpRequest())
			{
				canvas32->getSdlSurface();
			}
			// the final blow (HdKillCam): the frame goes to the screen enlarged around the victim
			Position voxel, focus;
			double zoom, pull, bars;
			if (HdKillCam::view(voxel, zoom, pull, bars))
			{
				_camera->convertVoxelToScreen(voxel, &focus);
				canvas32->copyZoomed(world, getX() * k, getY() * k, getWidth(), getHeight(), focus.x, focus.y, zoom, pull, bars);
				zoomed = true;
			}
			else if (viewScaled)
			{
				canvas32->copyZoomed(world, getX() * k, getY() * k, getWidth(), getHeight(), 0, 0, 1.0, 0.0, 0.0);
			}
			else
			{
				canvas32->copyTo(world, getX() * k, getY() * k);
			}
		}
		else
		{
			SDL_Rect target {};
			target.x = getX() * k;
			target.y = getY() * k;
			// on the video card: the bytes in the colours SDL's blit maps them to, its colour key 0 left out
			SDL_Surface *src = shown->getSdlSurface();
			HdGpuWorld &gpuWorld = HdGpuWorld::instance();
			bool handed = false;
			if (gpuWorld.on(world))
			{
				const SDL_Palette *pal = src->format->palette;
				if (src->format->BitsPerPixel == 8 && pal && (src->flags & SDL_SRCCOLORKEY) && src->format->colorkey == 0
					&& !(src->flags & SDL_SRCALPHA) && src->format->alpha == 255 && world->clip_rect.x == 0 && world->clip_rect.y == 0
					&& world->clip_rect.w == world->w && world->clip_rect.h == world->h)
				{
					Uint32 lut[256] = {};
					for (int i = 0; i < pal->ncolors && i < 256; ++i)
					{
						lut[i] = SDL_MapRGB(world->format, pal->colors[i].r, pal->colors[i].g, pal->colors[i].b);
					}
					handed = gpuWorld.pixels((const Uint8*)src->pixels, src->pitch, src->w, src->h, target.x, target.y, 1, lut,
						target.x, target.y, target.x + src->w, target.y + src->h) && !gpuWorld.verifying();
				}
				else
				{
					gpuWorld.cpu("a palette canvas");
				}
			}
			if (!handed)
			{
				SDL_BlitSurface(src, nullptr, world, &target);
			}
		}
		// the message's two lines are not in the canvas when the HD interface can draw them
		// itself: the canvas reaches the screen scaled, and a smeared line under a sharp one
		// reads worse than either alone. They go on top here, every frame, because the canvas
		// is only redrawn on demand while the HD layer is built anew for each frame
		if (_messageOnCanvas && _message->hdText() && HdUi::active())
		{
			_message->hdDrawAt(getX(), getY());
		}
		// the hit chance and the unit numbers, kept by the last draw() in canvas pixels (the kill camera's
		// enlarged frame has no cursor of its own to stand by: they wait for the plain one)
		if (_hdLabelsOn && !_hdLabels.empty() && !zoomed && HdUi::active())
		{
			HdUi &ui = HdUi::instance();
			const HdUi::FontMetrics &m = ui.metrics(_game->getMod()->getFont("FONT_SMALL"));
			ui.setClip(getX(), getY(), getWidth(), getHeight());
			for (const HdLabel &label : _hdLabels)
			{
				// canvas pixels are view pixels: the battle view zoom moves the labels with the map, their letters keep their size
				const int wx = getX() * k + label.x * getWidth() / _viewWidth, wy = getY() * k + label.y * getHeight() / _viewHeight;
				if (label.tag)
				{
					if (label.scale != 1.0f || label.weight != 1.0f)
					{
						// the plate keeps its centre: the classic one is 5 rows of digit and 2 of border
						ui.drawMapTag(label.text, wx, wy + (int)std::lround((1.0f - label.scale) * 3.5f * k), label.face, label.back, label.edge, label.scale, label.weight);
					}
					else
					{
						ui.drawMapTag(label.text, wx, wy, label.face, label.back, label.edge);
					}
				}
				else if (label.cap > 0.0f)
				{
					// a line box as tall as the capitals: their tops stand at wy
					const int cx = label.centre ? wx - (int)std::lround(ui.ttfWidth(label.text, true, label.cap) * k / 2) : wx;
					ui.drawMapText(label.text, label.cap, label.cap, cx, wy, label.face, label.edge, label.weight);
				}
				else if (label.scale != 1.0f || label.weight != 1.0f)
				{
					// the small font's text by the player's percent, kept round the middle of the usual box
					const int cx = wx + (int)std::lround((1.0f - label.scale) * ui.ttfWidth(label.text, true, m.cap) * k / 2);
					const int cy = wy + (int)std::lround((1.0f - label.scale) * m.cap * k / 2);
					ui.drawMapText(label.text, m.cap * label.scale, (float)m.lineH * label.scale, cx, cy, label.face, label.edge, label.weight);
				}
				else
				{
					ui.drawMapText(label.text, m.cap, (float)m.lineH, wx, wy, label.face, label.edge);
				}
			}
			ui.clearClip();
		}
	}
}

bool Map::hdLabelsWanted() const
{
	return HdUi::skin() && HdUi::instance().hasFonts();
}

/**
 * Is this battle in vacuum? The mod's table hd/vacuum.txt names the environments (enviroEffects types, one a line,
 * # comments), so the engine knows no mod's names. Looked up once a battle; only the picture asks it.
 * @return True when the battle's environment is in the table.
 */
bool Map::hdVacuum()
{
	if (_hdVacuum >= 0)
	{
		return _hdVacuum == 1;
	}
	_hdVacuum = 0;
	const RuleEnviroEffects *enviro = _save->getEnviroEffects();
	const std::string path = HdSprites::artPath("vacuum.txt");
	std::unique_ptr<std::istream> in = enviro && FileMap::fileExists(path) ? FileMap::getIStream(path) : nullptr;
	std::string line;
	while (in && std::getline(*in, line))
	{
		if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
		{
			line.erase(0, 3);
		}
		std::istringstream fields(line);
		std::string name;
		if (fields >> name && name[0] != '#' && name == enviro->getType())
		{
			_hdVacuum = 1;
			break;
		}
	}
	Log(LOG_INFO) << "HD vacuum: environment " << (enviro ? enviro->getType() : "-") << " -> " << _hdVacuum;
	return _hdVacuum == 1;
}

void Map::drawAccuracy(HdCanvas *canvas, int x, int y)
{
	if (!_hdLabelsOn)
	{
		_txtAccuracy->draw();
		canvas->blitClassic(_txtAccuracy, x, y, _k);
		return;
	}
	// the colour rule of the high-contrast classic text: shade 1 x 3 is the face, shade 5 x 3 the outline;
	// the colours are the map's, as the canvas paints the baked text's indices with them (the text keeps
	// the palette it was made with, and that one is not the battle's)
	const SDL_Color *pal = getPalette();
	const Uint8 c = _txtAccuracy->getColor();
	HdLabel label;
	label.text = Unicode::convUtf8ToUtf32(_txtAccuracy->getText());
	label.x = x;
	label.y = y;
	label.face = HdUi::rgba(pal[(Uint8)(c + 3)]);
	label.edge = HdUi::rgba(pal[(Uint8)(c + 15)]);
	label.scale = std::max(50, std::min(100, Options::oxceHdAimNumSize)) / 100.0f;
	label.weight = std::max(50, std::min(100, Options::oxceHdAimNumWeight)) / 100.0f;
	_hdLabels.push_back(label);
}

void Map::refreshAIProgress(int progress)
{
	if (_save->getSide() == FACTION_NEUTRAL)
	{
		_message->setProgressBarColor(_neutralBarColor, _borderBarColor);
	}
	else
	{
		_message->setProgressBarColor(_hostileBarColor, _borderBarColor);
	}
	_message->setProgressValue(progress);
}

/**
 * Replaces a certain amount of colors in the surface's palette.
 * @param colors Pointer to the set of colors.
 * @param firstcolor Offset of the first color to replace.
 * @param ncolors Amount of colors to replace.
 */
void Map::setPalette(const SDL_Color *colors, int firstcolor, int ncolors)
{
	Surface::setPalette(colors, firstcolor, ncolors);
	if (_canvas)
	{
		_canvas->setPalette(colors, firstcolor, ncolors);
	}
	if (_messageCanvas)
	{
		_messageCanvas->setPalette(colors, firstcolor, ncolors);
	}
	for (auto* mds : *_save->getMapDataSets())
	{
		mds->getSurfaceset()->setPalette(colors, firstcolor, ncolors);
	}
	_message->setPalette(colors, firstcolor, ncolors);
	if (_messageScratch)
	{
		// the scratch the message is drawn into blits index to index only while it carries the same palette
		_messageScratch->setPalette(colors, firstcolor, ncolors);
	}
	refreshHiddenMovementBackground();
	_message->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_message->setText(_game->getLanguage()->getString("STR_HIDDEN_MOVEMENT"), _game->getLanguage()->getString("STR_THINKING"));
}

void Map::refreshHiddenMovementBackground()
{
	_message->setBackground(_game->getMod()->getSurface(_save->getHiddenMovementBackground()));
}

/**
 * Get shade of wall.
 * @param part For what wall do calculations.
 * @param tileFrot Tile of wall.
 * @return Current shade of wall.
 */
int Map::getWallShade(TilePart part, Tile* tileFrot)
{
	int shade;
	if (tileFrot->isDiscovered(O_FLOOR))
	{
		shade = reShade(tileFrot);
	}
	else
	{
		shade = 16;
	}
	if (part)
	{
		if ((tileFrot->isDoor(part) || tileFrot->isUfoDoor(part)) && tileFrot->isDiscovered(part))
		{
			Position offset =
				part == O_NORTHWALL ? Position(1,0,0) :
				part == O_WESTWALL ? Position(0,1,0) :
					throw Exception("Unsupported tile part for wall shade");

			Tile *tileBehind = _save->getTile(tileFrot->getPosition() - offset);

			shade = std::min(reShade(tileFrot), tileBehind ? tileBehind->getShade() + 5 : 16);
		}
	}
	return shade;
}

Tile *Map::turnedWall(const Position &pos, bool left, TilePart &part) const
{
	const Position step = _camera->viewStepToWorld(left ? Position(-1, 0, 0) : Position(0, -1, 0));
	// the edge between a tile and its neighbour belongs to the one on its east or south side
	if (step.x != 0)
	{
		part = O_WESTWALL;
		return _save->getTile(step.x < 0 ? pos : pos + Position(1, 0, 0));
	}
	part = O_NORTHWALL;
	return _save->getTile(step.y < 0 ? pos : pos + Position(0, 1, 0));
}

Map::TurnedObject Map::turnedObject(int bigWall) const
{
	TurnedObject result = { bigWall < 6 || bigWall == 9, false, 0, 0 };
	const int rot = _camera->getRotation();
	// the edges of the tile as bits: west 1, north 2, east 4, south 8; a quarter turn moves each to the next
	static const int edges[10] = { 0, 0, 0, 0, 1, 2, 4, 8, 12, 3 };
	if (rot == 0 || bigWall < 4 || bigWall > 9)
	{
		return result;
	}
	const int set = edges[bigWall];
	const int view = ((set << rot) | (set >> (4 - rot))) & 15;
	result.back = (view & 12) == 0;
	result.mirror = (rot & 1) != 0;
	// mirroring the frame swaps west with north and east with south
	const int drawn = result.mirror ? (((set & 5) << 1) | ((set & 10) >> 1)) : set;
	// where a frame shows each edge set (base pixels of the 32x40 frame)
	auto anchor = [](int s, int &x, int &y)
	{
		switch (s)
		{
		case 1: x = 8; y = 28; break;
		case 2: x = 24; y = 28; break;
		case 4: x = 24; y = 36; break;
		case 8: x = 8; y = 36; break;
		case 3: x = 16; y = 24; break;
		case 6: x = 32; y = 32; break;
		case 12: x = 16; y = 40; break;
		default: x = 0; y = 32; break; // 9: south and west
		}
	};
	int vx, vy, dx, dy;
	anchor(view, vx, vy);
	anchor(drawn, dx, dy);
	result.dx = (vx - dx) * _k;
	result.dy = (vy - dy) * _k;
	return result;
}

int Map::turnedDir(int dir) const
{
	return (dir >= 0 && dir < 8) ? (dir + 2 * _camera->getRotation()) % 8 : dir;
}

/**
 * HD interface, oxceHdPathStretch: a path preview's arrow. A step that costs the usual (4 TU straight, 6 diagonal) is
 * the one arrow, as it was; a dearer one (sand, swamp, tall grass) is two or three arrows one behind another along
 * the way, so the hard ground shows at a glance. Picture only: the cost is what the pathfinding already counted.
 */
void Map::blitPathArrow(HdCanvas *canvas, SurfaceRaw<const Uint8> frame, int x, int y, int newBaseColor, const Tile *tile, const Position &mapPosition)
{
	int copies = 1;
	Position along;
	if (Options::oxceHdPathStretch && tile->getPreview() >= 0 && tile->getPreview() < 8)
	{
		const int twelfths = tile->getPreviewStep();
		copies = twelfths < 18 ? 1 : (twelfths < 30 ? 2 : 3);
		if (copies > 1)
		{
			Position vec, from, to;
			Pathfinding::directionToVector(tile->getPreview(), &vec);
			_camera->convertMapToScreen(mapPosition, &from);
			_camera->convertMapToScreen(mapPosition + vec, &to);
			along = to - from; // one tile on, in screen pixels
		}
	}
	for (int i = 0; i < copies; ++i)
	{
		// a quarter of a tile apart, the whole row centred on the tile; the head ends on top
		const int at = 2 * i - (copies - 1);
		canvas->blit(frame, x + along.x * at / 8, y + along.y * at / 8, 0, false, newBaseColor);
	}
}

/**
 * Check two positions if have same XY cords
 */
static bool positionHaveSameXY(Position a, Position b)
{
	return a.x == b.x && a.y == b.y;
}

/**
 * Check two positions if have same XY cords
 */
static bool positionInRangeXY(Position a, Position b, int diff)
{
	return std::abs(a.x - b.x) <= diff && std::abs(a.y - b.y) <= diff;
}

namespace
{

/// Ticks of the animation timer (100 ms) the sway of a hanging unit takes to fade in or out, so taking off or landing does not jump (Map::hoverBob).
constexpr int HOVER_FADE_STEPS = 4;

int getShadePulseForFrame(int shade, int frame)
{
	if (shade > 7) shade = 7;
	if (shade < 2) shade = 2;
	shade += (ArrowBobOffsets[frame % 8] * 2 - 2);
	return shade;
}

}

/**
 * HD: true when the battle is on an orbital map (enviro effects STR_ENVIRO_SPACE, the ORBIT_* terrains of Piratez): no sun
 * lights the ground there, so units cast no HD shadow (ticket XP-000446). Not STR_ENVIRO_MOON, not the freighter.
 * The string compare runs only when the battle's enviro effects change (a new battle or stage), not per unit per frame.
 */
bool hdOrbitalMap(const SavedBattleGame *save)
{
	static const RuleEnviroEffects *seen = nullptr;
	static bool known = false, orbital = false;
	const RuleEnviroEffects *env = save->getEnviroEffects();
	if (!known || env != seen)
	{
		seen = env;
		known = true;
		orbital = env && env->getType() == "STR_ENVIRO_SPACE";
	}
	return orbital;
}

/**
 * Draw part of unit graphic that overlap current tile.
 * @param surface
 * @param unitTile
 * @param currTile
 * @param currTileScreenPosition
 * @param shade
 * @param obstacleShade
 * @param topLayer
 */
void Map::drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position currTileScreenPosition, bool topLayer, BattleUnit* movingUnit)
{
	const int tileFoorWidth = 32 * _k;
	const int tileFoorHeight = 16 * _k;
	const int tileHeight = 40 * _k;

	if (!unitTile)
	{
		return;
	}
	BattleUnit* bu = unitTile->getOverlappingUnit(_save, TUO_ALWAYS);
	Position unitOffset;
	bool unitFromBelow = false;
	bool unitFromAbove = false;
	if (bu)
	{
		if (bu != unitTile->getUnit())
		{
			unitFromBelow = true;
		}
	}
	else if (movingUnit && unitTile == currTile)
	{
		auto* upperTile = _save->getAboveTile(unitTile);
		if (upperTile && upperTile->hasNoFloor(_save))
		{
			bu = upperTile->getUnit();
		}
		if (bu != movingUnit)
		{
			return;
		}
		unitFromAbove = true;
	}
	else
	{
		return;
	}

	if (!(bu->getVisible() || _save->getDebugMode()))
	{
		return;
	}

	unitOffset.x = unitTile->getPosition().x - bu->getPosition().x;
	unitOffset.y = unitTile->getPosition().y - bu->getPosition().y;
	int part = unitOffset.x + unitOffset.y*2;
	const bool turned = _camera->getRotation() != 0;
	if (turned)
	{
		// HD lab: the part of a big unit is its quarter on the screen: the offset in the turned view, from
		// the unit's corner nearest the top of the screen
		const int s = bu->getArmor()->getSize() - 1;
		const Position corner = _camera->worldStepToView(Position(s, s, 0));
		Position viewOffset = _camera->worldStepToView(unitOffset);
		if (corner.x < 0) viewOffset.x += s;
		if (corner.y < 0) viewOffset.y += s;
		part = viewOffset.x + viewOffset.y * 2;
	}

	bool moving = bu->getStatus() == STATUS_WALKING || bu->getStatus() == STATUS_FLYING;
	int bonusWidth = moving ? 0 : tileFoorWidth;
	int topMargin = 0;
	int bottomMargin = 0;

	//if unit is from below then we draw only part that in in tile
	if (unitFromBelow)
	{
		bottomMargin = -tileFoorHeight / 2;
		topMargin = tileFoorHeight;
	}
	else if (topLayer)
	{
		topMargin = 2 * tileFoorHeight;
	}
	else
	{
		const Tile *top = _save->getAboveTile(unitTile);
		if (top && top->getOverlappingUnit(_save, TUO_ALWAYS) == bu)
		{
			topMargin = -tileFoorHeight / 2;
		}
		else
		{
			topMargin = tileFoorHeight;
		}
	}

	GraphSubset mask = GraphSubset(tileFoorWidth + bonusWidth, tileHeight + topMargin + bottomMargin).offset(currTileScreenPosition.x - bonusWidth / 2, currTileScreenPosition.y - topMargin);

	if (moving)
	{
		GraphSubset leftMask = mask.offset(-tileFoorWidth/2, 0);
		GraphSubset rightMask = mask.offset(+tileFoorWidth/2, 0);
		// (the masks are the screen's: the direction as the view shows it)
		int direction = turnedDir(bu->getMoveDirection());
		Position partCurr = currTile->getPosition();
		Position partDest = bu->getDestination() + unitOffset;
		Position partLast = bu->getLastPosition() + unitOffset;
		bool isTileDestPos = positionHaveSameXY(partDest, partCurr);
		bool isTileLastPos = positionHaveSameXY(partLast, partCurr);

		if (unitFromAbove && partLast != unitTile->getPosition())
		{
			//this tile is below moving unit and it do not change levels, nothing to draw
			return;
		}

		//adjusting mask
		if (positionHaveSameXY(partLast, partDest))
		{
			if (currTile == unitTile)
			{
				//no change
			}
			else
			{
				//nothing to draw
				return;
			}
		}
		else if (isTileDestPos)
		{
			//unit is moving to this tile
			switch (direction)
			{
			case 0:
			case 1:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 2:
				//no change
				break;
			case 3:
				//no change
				break;
			case 4:
				//no change
				break;
			case 5:
			case 6:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 7:
				//nothing to draw
				return;
			}
		}
		else if (isTileLastPos)
		{
			//unit is exiting this tile
			switch (direction)
			{
			case 0:
				//no change
				break;
			case 1:
			case 2:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 3:
				//nothing to draw
				return;
			case 4:
			case 5:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 6:
				//no change
				break;
			case 7:
				//no change
				break;
			}
		}
		else
		{
			// (the neighbours on the left and the right of the screen: in a turned view, other ones of the map)
			Position leftPos = partCurr + (turned ? _camera->viewStepToWorld(Position(-1, 0, 0)) : Position(-1, 0, 0));
			Position rightPos = partCurr + (turned ? _camera->viewStepToWorld(Position(0, -1, 0)) : Position(0, -1, 0));
			if (!topLayer && (partDest.z > partCurr.z || partLast.z > partCurr.z))
			{
				//unit change layers, it will be drawn by upper layer not lower.
				return;
			}
			else if (
				(direction == 1 && (partDest == rightPos || partLast == leftPos)) ||
				(direction == 5 && (partDest == leftPos || partLast == rightPos)))
			{
				mask = GraphSubset(tileFoorWidth, tileHeight + 2 * tileFoorHeight).offset(currTileScreenPosition.x, currTileScreenPosition.y - 2 * tileFoorHeight);
			}
			else
			{
				//unit is not moving close to tile
				return;
			}
		}
	}
	else if (unitTile != currTile || unitFromAbove)
	{
		return;
	}

	Position tileScreenPosition;
	_camera->convertMapToScreen(unitTile->getPosition() + Position(0,0, (-unitFromBelow) + (+unitFromAbove)), &tileScreenPosition);
	tileScreenPosition += _camera->getMapOffset();

	//get shade helpers
	auto getTileShade = [&](Tile* tile)
	{
		return tile ? (tile->isDiscovered(O_FLOOR) ? reShade(tile) : 16) : 16;
	};
	auto getMixedTileShade = [&](Tile* tile, int heightOffset, bool below)
	{
		int shadeLower = 0;
		int shadeUpper = 0;
		if (below)
		{
			shadeLower = getTileShade(_save->getBelowTile(tile));
			shadeUpper = getTileShade(tile);
		}
		else
		{
			shadeLower = getTileShade(tile);
			shadeUpper = getTileShade(_save->getAboveTile(tile));
		}

		return Interpolate(shadeLower, shadeUpper, -heightOffset, Position::TileZ);
	};

	// draw unit
	int shade = 0;
	UnitWalkingOffset offsets = calculateWalkingOffset(bu);
	if (moving)
	{
		const Position start = bu->getPosition();
		const Position end = bu->getDestination();
		const auto minLevel = std::min(start.z, end.z); // Sint16
		const int startShade = getMixedTileShade(_save->getTile(start), start.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		const int endShade = getMixedTileShade(_save->getTile(end), end.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		shade = Interpolate(startShade, endShade, offsets.NormalizedMovePhase, 16);
	}
	else
	{
		shade = getMixedTileShade(currTile, offsets.TerrainLevelOffset, unitFromBelow);
		if (_showObstacles && unitTile->getObstacle(4))
		{
			shade = getShadePulseForFrame(shade, _animFrame);
		}
	}
	if (_debugVisionMode == 1)
	{
		shade = std::min(+NIGHT_VISION_SHADE, shade);
	}
	HdDrawTimer timer(HdDrawStats::frame.unitsUs);
	// HD: the shadow on the floor, under the piece drawn here and cut by its mask; not under a unit hanging with no
	// floor, nor under the top of one reaching up from the level below (its floor is there); not in the turned view;
	// not under water (depth > 0: no sun there) nor on an orbital map (ticket XP-000446); weaker in the dusk, none at night
	// (the strength of the global shade, ticket XP-000447)
	const int shadowStrength = Options::oxceHdUnitShadow ? unitShadowStrength(_save->getGlobalShade()) : 0;
	if (shadowStrength > 0 && _canvas->getHdMode() != HD_MODE_NEAREST && _save->getDepth() <= 0 && !hdOrbitalMap(_save) && !unitFromBelow && !unitFromAbove && !turned
		&& !bu->isFloating() && !bu->isOut() && part < bu->getArmor()->getSize() * bu->getArmor()->getSize())
	{
		const Position bob = hoverBob(bu);
		_canvas->blitFrame(unitShadow(bu->getArmor()->getSize(), part, _k, shadowStrength), tileScreenPosition.x + offsets.ScreenOffset.x - bob.x,
			tileScreenPosition.y + offsets.ScreenOffset.y - bob.y + 24 * _k, mask);
	}
	// what a mod shows under the unit (ticket XP-000661): cut by the same mask, so it goes with the unit from tile to tile and
	// is covered by whatever covers its feet; at its feet too when it hangs in the air
	if (bu->getDisplayRing() && !bu->isOut() && bu->getStatus() != STATUS_COLLAPSING && part < bu->getArmor()->getSize() * bu->getArmor()->getSize())
	{
		const Position bob = hoverBob(bu);
		const int ringX = tileScreenPosition.x + offsets.ScreenOffset.x - bob.x, ringY = tileScreenPosition.y + offsets.ScreenOffset.y - bob.y + 24 * _k;
		const int row = bu->getDisplayRingColor() & 0xF0, size = bu->getArmor()->getSize();
		// a breath of 1.6 seconds
		const int phase = _animFrame % (2 * UNIT_RING_LEVELS);
		const int level = bu->getDisplayRing() == BattleUnit::DISPLAY_RING_PULSE ? std::abs(UNIT_RING_LEVELS - phase) : UNIT_RING_LEVELS;
		if (_canvas->getHdMode() != HD_MODE_NEAREST)
		{
			const SDL_Color *pal = getPalette();
			_canvas->blitFrame(unitRing(size, part, _k, HdUi::rgba(pal[row + 2]), HdUi::rgba(pal[row + 14]), level), ringX, ringY, mask);
		}
		else
		{
			_canvas->blit(unitRingClassic(size, part, _k, row, level), ringX, ringY, 0, mask);
		}
	}
	// the facing indicator: with Alt held, or always (HD option, only what Alt shows)
	unitSprite.draw(bu, part, tileScreenPosition.x + offsets.ScreenOffset.x, tileScreenPosition.y + offsets.ScreenOffset.y, shade, mask, (_isAltPressed || (Options::oxceHdAltInfo & 1)) && !_isCtrlPressed);
}

void Map::drawTerrain(HdCanvas *surface)
{
	_isAltPressed = _game->isAltPressed(true);
	_isCtrlPressed = _game->isCtrlPressed(true);
	updateBlastArea(surface);
	updateAimHints(surface);
	// HD render: the SCC field of addressed walls follows the map size and the packs; on other frames
	// this is a comparison of four numbers
	static const int addressObstacleEvery = [] { const char *p = getenv("OXCE_HD_ADDRESS_OBSTACLE"); return p ? atoi(p) : 0; }();
	if (_hdTerrainAddress)
	{
		addressTestReload();
		_wallField.update(_save->getMapSizeX(), _save->getMapSizeY(), _save->getMapSizeZ());
	}
	// HD render: combat effect clips not drawn for a while go, before this frame records any
	HdFx::trim();
	HdFx::clearTips();
	SurfaceRaw<const Uint8> tmpSurface;
	Tile *tile;
	int beginX = 0, endX = _save->getMapSizeX() - 1;
	int beginY = 0, endY = _save->getMapSizeY() - 1;
	int beginZ = 0, endZ = _save->getMapSizeZ() - 1;
	Position mapPosition, screenPosition, bulletPositionScreen, movingUnitPosition;
	int bulletLowX=16000, bulletLowY=16000, bulletLowZ=16000, bulletHighX=0, bulletHighY=0, bulletHighZ=0;
	// HD render (XP-000310): a fast bullet flies more voxels a frame than its tracer has stamps, so between two frames part
	// of the way was never drawn and the bullet blinked. In HD the stamps of the trail are spread over the whole jump of a
	// frame (the gaps between them are filled below); the classic path and the slow bullets keep a stamp a voxel
	const int bulletSpan = (_projectile && !_projectile->getItem() && _k > 1 && surface->getHdMode() != HD_MODE_NEAREST) ?
		std::max((int)BULLET_SPRITES, _projectile->getSpeed()) : (int)BULLET_SPRITES;
	const auto bulletBack = [&](int i) { return i * bulletSpan / BULLET_SPRITES; }; // voxels behind the head of stamp i
	int dummy;
	BattleUnit *movingUnit = _save->getTileEngine()->getMovingUnit();
	int tileShade, tileColor, obstacleShade;
	UnitSprite unitSprite(surface, _game->getMod(), _save, _animFrame, _save->getDepth() != 0,
		_isTFTD ? ArrowColorsTFTD[1] : ArrowColorsUFO[1], _isTFTD ? ArrowColorsTFTD[2] : ArrowColorsUFO[2]);
	unitSprite.setScale(_k);
	ItemSprite itemSprite(surface, _game->getMod(), _save, _animFrame);
	// HD lab: the turned view - the cells go in the view's order, each drawing the world tile turned there
	const int rot = _camera->getRotation();
	const bool turned = rot != 0;
	const bool hdFrames = surface->getHdMode() != HD_MODE_NEAREST;
	// XP-000629: the cursor over a cell not seen yet is put off till all the cells are drawn - the black shapes of the
	// unseen cells would cut it and tell a wall from a void; HD modes only, mode 0 draws it in its place as it was
	const bool cursorWhole = hdFrames && Options::oxceHdCursorWhole;
	struct LateCursor { Tile *tile; Position screen; };
	std::vector<LateCursor> lateCursor;
	if (turned && !_turn)
	{
		_turn = new HdTurn();
	}
	if (_turn)
	{
		_turn->frame(); // before the first command of this frame: turned HD frames over their budget go here
	}
	if (turned && !_turnGroups)
	{
		_turnGroups = new HdTurnGroups();
		_turnGroups->build(_save);
	}
	unitSprite.setDirectionShift(2 * rot);

	// HD render: a thrown explosive with a reticle style of its own (oxceHdReticleExplosive) is drawn with the reticle
	// frames instead of the throw box; the throw mark stays over it
	const bool explosiveReticle = _cursorType == CT_THROW && _aimKind == AIM_EXPLOSIVE && Options::oxceHdReticleExplosive > 0
		&& _k > 1 && surface->getHdMode() != HD_MODE_NEAREST;

	NumberText *_numWaypid = 0;

	// if we got bullet, get the highest x and y tiles to draw it on
	if (_projectile && _explosions.empty())
	{
		int part = _projectile->getItem() ? 0 : BULLET_SPRITES-1;
		for (int i = 0; i <= part; ++i)
		{
			const Position bp = _projectile->getPosition(1 - bulletBack(i));
			if (bp.x < bulletLowX)
				bulletLowX = bp.x;
			if (bp.y < bulletLowY)
				bulletLowY = bp.y;
			if (bp.z < bulletLowZ)
				bulletLowZ = bp.z;
			if (bp.x > bulletHighX)
				bulletHighX = bp.x;
			if (bp.y > bulletHighY)
				bulletHighY = bp.y;
			if (bp.z > bulletHighZ)
				bulletHighZ = bp.z;
		}
		// divide by 16 to go from voxel to tile position
		bulletLowX = bulletLowX / 16;
		bulletLowY = bulletLowY / 16;
		bulletLowZ = bulletLowZ / 24;
		bulletHighX = bulletHighX / 16;
		bulletHighY = bulletHighY / 16;
		bulletHighZ = bulletHighZ / 24;

		// if the projectile is outside the viewport - center it back on it
		_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);

		if (_projectileInFOV && _followProjectile)
		{
			Position newCam = _camera->getMapOffset();
			if (newCam.z != bulletHighZ) //switch level
			{
				newCam.z = bulletHighZ;
				if (_projectileInFOV)
				{
					_camera->setMapOffset(newCam);
					_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
				}
			}
			if (_smoothCamera)
			{
				if (_launch)
				{
					_launch = false;
					if ((bulletPositionScreen.x < 1 || bulletPositionScreen.x > surface->getWidth() - 1 ||
						bulletPositionScreen.y < 1 || bulletPositionScreen.y > _visibleMapHeight - 1))
					{
						_camera->centerOnPosition(Position(bulletLowX, bulletLowY, bulletHighZ), false);
						_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
					}
				}
				if (!_smoothingEngaged)
				{
					if (bulletPositionScreen.x < 1 || bulletPositionScreen.x > surface->getWidth() - 1 ||
						bulletPositionScreen.y < 1 || bulletPositionScreen.y > _visibleMapHeight - 1)
					{
						_smoothingEngaged = true;
					}
				}
				else
				{
					_camera->jumpXY((surface->getWidth() / _k / 2) * _k - bulletPositionScreen.x, (_visibleMapHeight / _k / 2) * _k - bulletPositionScreen.y);
				}
			}
			else
			{
				bool enough;
				do
				{
					enough = true;
					if (bulletPositionScreen.x < 0)
					{
						_camera->jumpXY(+surface->getWidth(), 0);
						enough = false;
					}
					else if (bulletPositionScreen.x > surface->getWidth())
					{
						_camera->jumpXY(-surface->getWidth(), 0);
						enough = false;
					}
					else if (bulletPositionScreen.y < 0)
					{
						_camera->jumpXY(0, +_visibleMapHeight);
						enough = false;
					}
					else if (bulletPositionScreen.y > _visibleMapHeight)
					{
						_camera->jumpXY(0, -_visibleMapHeight);
						enough = false;
					}
					_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
				}
				while (!enough);
			}
		}
		if (turned)
		{
			// HD lab: the box of the bullet in the view's tiles (its corners go to corners)
			const Position a = _camera->worldToView(Position(bulletLowX, bulletLowY, 0));
			const Position b = _camera->worldToView(Position(bulletHighX, bulletHighY, 0));
			bulletLowX = std::min(a.x, b.x);
			bulletHighX = std::max(a.x, b.x);
			bulletLowY = std::min(a.y, b.y);
			bulletHighY = std::max(a.y, b.y);
		}
	}

	HdClassicShot classicShot;
	hdFindClassicShot(classicShot, turned, hdFrames);

	// get corner map coordinates to give rough boundaries in which tiles to redraw are
	_camera->convertScreenToView(0, 0, &beginX, &dummy);
	_camera->convertScreenToView(surface->getWidth(), 0, &dummy, &beginY);
	_camera->convertScreenToView(surface->getWidth() + _spriteWidth, surface->getHeight() + _spriteHeight, &endX, &dummy);
	_camera->convertScreenToView(0, surface->getHeight() + _spriteHeight, &dummy, &endY);
	beginY -= (_camera->getViewLevel() * 2);
	beginX -= (_camera->getViewLevel() * 2);
	if (beginX < 0)
		beginX = 0;
	if (beginY < 0)
		beginY = 0;

	if (!_camera->getShowAllLayers())
	{
		endZ = std::min(endZ, _camera->getViewLevel());
	}
	if (_camera->getShowSingleLayer())
	{
		beginZ = _camera->getViewLevel();
		endZ = _camera->getViewLevel();
	}


	bool pathfinderTurnedOn = _save->getPathfinding()->isPathPreviewed();

	// HD render (XP-000451): the cursor frame is drawn in the pass of its own tile and the volumetric smoke and fire of the
	// tiles in front of it come later and bury it; within one tile of the cursor (its floor and the one above) they are drawn
	// see-through, so the frame shows. Walls, units and items in front still cover it, as in the classic frame.
	// Only while the battle cursor is shown (not in a projectile's flight, the enemy's turn, nor over the icons).
	const bool cursorFadeOn = hdFrames && _cursorType != CT_NONE && !_save->getBattleState()->getMouseOverIcons();

	if (!_waypoints.empty() || (pathfinderTurnedOn && (_previewSettingTu || _previewSettingEnergy)))
	{
		_numWaypid = new NumberText(15, 15, 20, 30);
		_numWaypid->setPalette(getPalette());
		_numWaypid->setColor(pathfinderTurnedOn ? _messageColor + 1 : Palette::blockOffset(1));
	}

	if (movingUnit)
	{
		movingUnitPosition = movingUnit->getPosition();
	}

	// HD lab: the place of a tile in the order the cells go here (its index unturned)
	auto cellOrder = [&](const Position &pos)
	{
		if (!turned)
			return _save->getTileIndex(pos);
		const Position view = _camera->worldToView(pos);
		return (view.z * _camera->getViewSizeY() + view.y) * _camera->getViewSizeX() + view.x;
	};
	// HD lab: the view cell of a voxel (its tile unturned)
	auto viewCellOf = [&](const Position &voxel)
	{
		const Position cell(voxel.x / 16, voxel.y / 16, 0);
		return turned ? _camera->worldToView(cell) : cell;
	};
	// HD lab: the walls on the back edges of the view cell at mapPosition / screenPosition - the edge on the
	// left of the screen shows the west wall unturned, the one on the right the north wall; a wall of the other
	// part stands there mirrored. A cell past the map's far edges of the view draws only these (the walls of the
	// last tiles that face away from the view, which no tile of the map draws).
	auto drawTurnedWalls = [&]()
	{
		bool leftDrawn = false;
		for (int side = 0; side < 2; ++side)
		{
			const bool left = side == 0;
			TilePart part;
			Tile *owner = turnedWall(mapPosition, left, part);
			if (!owner)
				continue;
			SurfaceRaw<const Uint8> sprite = owner->getSprite(part);
			if (!sprite)
				continue;
			// a view painted for this turn stands as it is drawn: already on the diagonal of its slot
			const SurfaceRaw<const Uint8> view = hdFrames ? _turn->painted(sprite, rot, part) : SurfaceRaw<const Uint8>();
			if (view)
				sprite = view;
			else if (left != (part == O_WESTWALL))
				sprite = _turn->mirrored(sprite, hdFrames);
			int shade = getWallShade(part, owner);
			// a wall standing on the far tile of its edge is seen from this cell: known (the sight of this cell
			// discovers it) while its own tile is not, it is lit as this cell is, not black
			if (!owner->isDiscovered(O_FLOOR) && owner->isDiscovered(part))
			{
				Tile *front = _save->getTile(mapPosition);
				if (front && front != owner && front->isDiscovered(O_FLOOR))
					shade = reShade(front);
			}
			if (owner->getObstacle(part))
				shade = getShadePulseForFrame(shade, _animFrame);
			surface->blit(sprite, screenPosition.x, screenPosition.y - owner->getYOffset(part) * _k, shade, !left && leftDrawn, _nvColor);
			leftDrawn = leftDrawn || left;
		}
	};
	// HD lab: the frame of an object of the turned view - a view painted for this turn stands as it is drawn, in
	// its own place in the cell (no mirror, no shift); else the frame goes with its edge (turnedObject)
	auto objectTurned = [&](TurnedObject &placed, SurfaceRaw<const Uint8> sprite) -> SurfaceRaw<const Uint8>
	{
		const SurfaceRaw<const Uint8> view = hdFrames ? _turn->painted(sprite, rot, O_OBJECT) : SurfaceRaw<const Uint8>();
		if (view)
		{
			placed.dx = 0;
			placed.dy = 0;
			return view;
		}
		return placed.mirror ? _turn->mirrored(sprite, hdFrames) : sprite;
	};
	// HD lab: a tile whose object is a piece of a composite drawn whole (HdTurnGroups) does not draw it itself
	auto groupDrawn = [&](int tileIndex)
	{
		const int group = _turnGroups->memberOf(tileIndex);
		return group >= 0 && _turnGroups->active(group, rot, _turn, hdFrames);
	};
	// HD lab: the pieces of composites drawn whole that stand in the cell at mapPosition / screenPosition of the
	// turned view, those before its units (`back`) or after them: the cell gets the piece at its place in the
	// group's box as the view sees it - the whole as it is at turns 0 and 2, its mirror at turns 1 and 3
	auto drawGroupPieces = [&](int tileIndex, bool back, int shade, int pulseShade)
	{
		int count = 0;
		const int *groups = _turnGroups->covering(tileIndex, count);
		const bool mirror = (rot & 1) != 0;
		for (int i = 0; i < count; ++i)
		{
			const int group = groups[i];
			if (!_turnGroups->active(group, rot, _turn, hdFrames))
				continue;
			const Position corner = _turnGroups->corner(group), size = _turnGroups->size(group);
			const Position a = _camera->worldToView(corner);
			const Position b = _camera->worldToView(corner + Position(size.x - 1, size.y - 1, 0));
			const Position view = _camera->worldToView(mapPosition);
			const Position at(view.x - std::min(a.x, b.x), view.y - std::min(a.y, b.y), view.z - corner.z);
			Tile *source = _turnGroups->piece(group, mirror ? Position(at.y, at.x, at.z) : at);
			if (!source)
				continue;
			const int bigWall = source->getMapData(O_OBJECT)->getBigWall();
			if ((bigWall < 6 || bigWall == 9) != back)
				continue;
			SurfaceRaw<const Uint8> sprite = source->getSprite(O_OBJECT);
			if (!sprite)
				continue;
			if (mirror)
				sprite = _turn->mirrored(sprite, hdFrames);
			surface->blit(sprite, screenPosition.x, screenPosition.y - source->getYOffset(O_OBJECT) * _k,
				source->getObstacle(O_OBJECT) ? pulseShade : shade, false, _nvColor);
		}
	};
	// HD render: the parts of a collapsed building falling (HdFx::fall), each drawn in its cell's turn, as the
	// cells go here (by tile index)
	std::vector<std::pair<int, std::pair<const HdFx::Piece*, int>>> pieces;
	size_t nextPiece = 0;
	if (Options::oxceHdFx && surface->getHdMode() != HD_MODE_NEAREST)
	{
		std::vector<std::pair<const HdFx::Piece*, int>> falling;
		HdFx::falling(SDL_GetTicks(), falling);
		for (const auto &f : falling)
			if (_save->getTile(f.first->cell))
				pieces.push_back(std::make_pair(cellOrder(f.first->cell), f));
		std::stable_sort(pieces.begin(), pieces.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	}

	// a particle is a 2x2 pattern of size thresholds; at HD scale every cell becomes a k x k block (built once per frame, not per tile)
	const int pixelMaskBase[] = { 0, 2, 1, 3 };
	std::vector<int> pixelMaskArray(4 * _k * _k);
	for (int my = 0; my < 2 * _k; ++my)
		for (int mx = 0; mx < 2 * _k; ++mx)
			pixelMaskArray[my * 2 * _k + mx] = pixelMaskBase[(my / _k) * 2 + (mx / _k)];
	SurfaceRaw<int> pixelMask(pixelMaskArray, 2 * _k, 2 * _k);

	surface->lock();
	const Position cameraPos = _camera->getMapOffset();
	// XP-000263: the ground beyond the map's edge, under the map: only at HD scale above 1, not turned, not in vacuum
	if (Options::oxceHdBeyondEdge && _k > 1 && !turned && !_camera->getShowSingleLayer() && !hdVacuum())
	{
		hdDrawBeyondEdge(surface, cameraPos);
	}
	// XP-000380, XP-000382: the border of the field along the map's edge (HD scale above 1, not turned); without the ground beyond too
	const bool hdBorder = Options::oxceHdMapBorder > 0 && _k > 1 && !turned;
	if (hdBorder)
	{
		hdDrawMapBorder(surface, cameraPos, 0);
	}
	// HD lab: the turned view goes a cell past the map's far edges, for the walls that face away there
	const int rimX = endX + (turned && endX >= _camera->getViewSizeX() ? 1 : 0);
	const int rimY = endY + (turned && endY >= _camera->getViewSizeY() ? 1 : 0);
	hdGatherFlierShadows(cameraPos, endZ);
	hdGatherFlashLights();
	hdObserveSteps();
	// HD render (Options::oxceHdWeather): the weather of the battle - the ground goes with the floors, the air at the end
	const bool hdWeather = hdWeatherOn(surface);
	if (hdWeather)
	{
		hdWeatherRolls();
	}
	// XP-000572: a map with open sea (a ship) - the sea goes on beyond the map's edge on the water's level, HD scale above 1;
	// looked for once: the map lives for one battle
	if (_hdSeaZ == -2)
	{
		hdFindSea();
	}
	const bool hdSea = _k > 1 && !turned && _hdSeaZ >= beginZ && _hdSeaZ <= endZ && !_hdSeaTiles.empty();
	for (int itZ = beginZ; itZ <= endZ; itZ++)
	{
		bool topLayer = itZ == endZ;
		if (hdSea && itZ == _hdSeaZ)
			hdDrawSea(surface, cameraPos, itZ, false);
		if (hdSea && itZ == _hdSeaZ + 1)
			hdDrawSea(surface, cameraPos, _hdSeaZ, true);
		for (int viewY = beginY; viewY < rimY; viewY++)
		{
			for (int viewX = beginX; viewX < rimX; viewX++)
			{
				// HD lab: the cell of the view and the world tile turned to it (the same one unturned)
				const Position viewPosition(viewX, viewY, itZ);
				mapPosition = turned ? _camera->viewToWorld(viewPosition) : viewPosition;
				tile = _save->getTile(mapPosition);
				const int itX = mapPosition.x, itY = mapPosition.y;
				_camera->convertMapToScreen(mapPosition, &screenPosition);
				screenPosition += cameraPos;
				if (!tile)
				{
					// HD lab: a cell past the far edge of the view
					if (_hdLightOn)
						_canvas->setLight(nullptr);
					drawTurnedWalls();
					continue;
				}

				// only render cells that are inside the surface
				if (screenPosition.x > -_spriteWidth && screenPosition.x < surface->getWidth() + _spriteWidth &&
					screenPosition.y > -_spriteHeight && screenPosition.y < surface->getHeight() + _spriteHeight )
				{
					bool isUnitMovingNearby = movingUnit && positionInRangeXY(movingUnitPosition, mapPosition, 2);

					// XP-000572: what lies under the sea and is not seen yet stays under the water, not black
					if (hdSea && !tile->isDiscovered(O_FLOOR) && !tile->isDiscovered(O_WESTWALL) && !tile->isDiscovered(O_NORTHWALL)
						&& hdUnderSea(_save, mapPosition))
					{
						continue;
					}

					if (tile->isDiscovered(O_FLOOR))
					{
						tileShade = reShade(tile);
						obstacleShade = tileShade;
						if (_showObstacles)
						{
							if (tile->isObstacle())
							{
								obstacleShade = getShadePulseForFrame(tileShade, _animFrame);
							}
						}
						if (_hdLightOn)
						{
							updateHdLight(tile, tileShade, mapPosition);
						}
					}
					else if (hdSea && hdOpenSea(tile))
					{
						// XP-000572: open water (an animated floor no one can walk or fly over, nothing on it) shows before it is seen
						tileShade = reShade(tile);
						obstacleShade = tileShade;
						if (_hdLightOn)
						{
							updateHdLight(tile, tileShade, mapPosition);
						}
					}
					else
					{
						tileShade = 16;
						obstacleShade = 16;
						if (_hdLightOn)
						{
							_canvas->setLight(nullptr);
						}
					}

					tileColor = tile->getMarkerColor();

					// Draw floor
					tmpSurface = tile->getSprite(O_FLOOR);
					if (tmpSurface)
					{
						drawTileFloor(surface, tile, tmpSurface, mapPosition, screenPosition, tileShade, obstacleShade, turned, hdFrames, rot, hdWeather);
					}
					drawFloorMarks(surface, tile, mapPosition, screenPosition, turned);

					// HD render: the explosion area of what is aimed, on the floor of every tile it reaches that the player
					// has seen (not in the air above a level): the colour of the damage type, the stronger the power the denser;
					// and the collapse hint - the tiles whose building parts may fall after the explosion, in hazard stripes.
					// A hill is an object on a flat floor (terrain level below 0): the object would cover a diamond on the floor,
					// so on such a tile the diamonds go right after the object, lifted by the terrain level like the path marks.
					// Only where a unit can stand: crates, racks and tables are impassable (TU walk 255) and keep the diamond
					// under them, hills are walkable (XP-000346)
					const bool blastOnHill = _blastMax > 0 && tile->getTerrainLevel() < 0 && tile->getSprite(O_OBJECT)
						&& tile->getMapData(O_OBJECT)->getTUCost(MT_WALK) < 255
						&& (turned ? turnedObject(tile->getMapData(O_OBJECT)->getBigWall()).back : tile->isBackTileObject(O_OBJECT));
					auto drawBlastHint = [&](int lift)
					{
						if (_blastMax > 0 && tile->isDiscovered(O_FLOOR) && (itZ == 0 || tile->getMapData(O_FLOOR)))
						{
							const int blastPower = _blastPower[_save->getTileIndex(mapPosition)];
							if (blastPower > 0)
							{
								const float share = std::max(BLAST_ALPHA_FLOOR, std::min(1.0f, (float)blastPower / _blastMax));
								const int step = std::max(1, (int)std::lround(share * BLAST_ALPHA_STEPS));
								const int alpha = BLAST_ALPHA_MAX * step / BLAST_ALPHA_STEPS;
								surface->blitFrame(blastDiamond(_blastRgb, alpha, _k), screenPosition.x,
									screenPosition.y + 24 * _k - tile->getYOffset(O_FLOOR) * _k + lift);
							}
						}
						if (_blastMax > 0 && _blastFallCount > 0 && _blastFall[_save->getTileIndex(mapPosition)])
						{
							surface->blitFrame(fallDiamond(_k), screenPosition.x, screenPosition.y + 24 * _k - tile->getYOffset(O_FLOOR) * _k + lift);
						}
					};
					if (!blastOnHill)
					{
						drawBlastHint(0);
					}

					auto* unit = tile->getUnit();
					// XP-000630: only the box of the level looked at; the blue boxes of the levels below stay in their place,
					// under the floors above them, or they show through a solid floor
					const bool cursorLate = cursorWhole && itZ == _camera->getViewLevel() && !tile->isDiscovered(O_FLOOR);

					// Draw cursor back
					if (_cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons())
					{
						if (cursorLate)
							lateCursor.push_back({ tile, screenPosition });
						else
							drawCursorBack(surface, unit, screenPosition, itZ, explosiveReticle);
					}

					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in background of tile.
						constexpr static Position backPos[] =
						{
							Position(0, -1, 0),
							Position(-1, -1, 0),
							Position(-1, 0, 0),
						};

						for (size_t b = 0; b < std::size(backPos); ++b)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + (turned ? _camera->viewStepToWorld(backPos[b]) : backPos[b])), tile, screenPosition, topLayer);
						}
					}

					// Draw walls
					{
						// HD lab: the walls on the back edges of the view cell
						if (turned)
						{
							drawTurnedWalls();
						}
						drawTileWalls(surface, tile, mapPosition, screenPosition, turned, obstacleShade, addressObstacleEvery);
						// Draw object
						tmpSurface = tile->getSprite(O_OBJECT);
						if (tmpSurface && !(turned && groupDrawn(_save->getTileIndex(mapPosition))))
						{
							// HD lab: an object on an edge of its tile goes with the edge
							TurnedObject placed = turned ? turnedObject(tile->getMapData(O_OBJECT)->getBigWall()) : TurnedObject{ tile->isBackTileObject(O_OBJECT), false, 0, 0 };
							if (placed.back)
							{
								if (turned)
									tmpSurface = objectTurned(placed, tmpSurface);
								if (tile->getObstacle(O_OBJECT))
									surface->blit(tmpSurface, screenPosition.x + placed.dx, screenPosition.y + placed.dy - tile->getYOffset(O_OBJECT) * _k, obstacleShade, false, _nvColor);
								else
									surface->blit(tmpSurface, screenPosition.x + placed.dx, screenPosition.y + placed.dy - tile->getYOffset(O_OBJECT) * _k, tileShade, false, _nvColor);
							}
						}
						if (blastOnHill)
						{
							drawBlastHint(tile->getTerrainLevel() * _k);
						}
						if (turned)
							drawGroupPieces(_save->getTileIndex(mapPosition), true, tileShade, obstacleShade);
						// HD render: the collapsed parts that stood in this cell, on their way down
						if (nextPiece < pieces.size())
						{
							const int index = cellOrder(mapPosition);
							while (nextPiece < pieces.size() && pieces[nextPiece].first < index)
								++nextPiece;
							for (; nextPiece < pieces.size() && pieces[nextPiece].first == index; ++nextPiece)
							{
								const HdFx::Piece &piece = *pieces[nextPiece].second.first;
								const int down = pieces[nextPiece].second.second;
								const bool ground = piece.part == O_FLOOR && _hdGroundVariants && !turned;
								if (ground)
									surface->setGroundCell(true, mapPosition.x, mapPosition.y, mapPosition.z);
								surface->blit(piece.sprite, screenPosition.x, screenPosition.y + (down - piece.yOffset) * _k, tileShade, false, _nvColor);
								if (ground)
									surface->setGroundCell(false, 0, 0, 0);
							}
						}
						// draw an item on top of the floor (if any)
						BattleItem* item = tile->getTopItem();
						if (item)
						{
							drawFloorItem(surface, itemSprite, tile, item, screenPosition, tileShade, turned);
						}
					}

					// check if we got bullet && it is in Field Of View
					if (_projectile && _projectileInFOV)
					{
						drawProjectile(surface, itemSprite, classicShot, turned, viewX, viewY, itX, itY, itZ, tileShade, bulletLowX, bulletLowY, bulletHighX, bulletHighY, bulletSpan);
					}

					//draw particle clouds
					// a particle is a 2x2 pattern of size thresholds; at HD scale every cell becomes a k x k block
					const int vaporScreenOriginX = screenPosition.x + _spriteWidth / 2;
					const int vaporScreenOriginY = screenPosition.y + _spriteHeight - _spriteWidth / 2 + tile->getPosition().toVoxel().z * _k;
					const bool softVapor = surface->getHdMode() != HD_MODE_NEAREST;

					//draw particle clouds behind solder
					for (const Particle& p : getVaporParticle(tile, 0))
					{
						if (_k > 1 && p.isHdShot())
						{
							continue; // HD: the vapor of an energy shot with the classic shots (XP-000555)
						}
						if (softVapor)
						{
							// HD: a soft round puff at the particle's own place, fading smoothly (classic mode keeps the 2x2 pattern)
							const std::pair<int, int> o = p.getOffset16(_k);
							surface->drawVaporSoft(vaporScreenOriginX * 16 + o.first + _k * 16, vaporScreenOriginY * 16 + o.second + _k * 16, p.getSize(), _k, vaporTintSoft(p));
							continue;
						}
						int vaporX = vaporScreenOriginX + p.getOffsetX() * _k;
						int vaporY = vaporScreenOriginY + p.getOffsetY() * _k;
						auto transparetOffsets = vaporLut(p);

						surface->drawVapor(pixelMask, vaporX, vaporY, p.getSize(), transparetOffsets, vaporTint(p));
					}

					// HD render (Options::oxceHdWeather): a tumbleweed whose front-most tile this is, before the units of the tile
					if (hdWeather && _hdWeatherRollCount > 0 && !turned && itZ == 0 && tile->isDiscovered(O_FLOOR))
					{
						hdWeatherRollsAt(surface, mapPosition, screenPosition, tileShade);
					}

					unit = tile->getUnit();
					// Draw soldier from this tile, below or above
					drawUnit(unitSprite, tile, tile, screenPosition, topLayer, isUnitMovingNearby ? movingUnit : nullptr);

					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in foreground of tile.
						constexpr static Position frontPos[] =
						{
							Position(-1, +1, 0),
							Position(0, +1, 0),
							Position(+1, +1, 0),
							Position(+1, 0, 0),
							Position(+1, -1, 0),
						};

						for (size_t f = 0; f < std::size(frontPos); ++f)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + (turned ? _camera->viewStepToWorld(frontPos[f]) : frontPos[f])), tile, screenPosition, topLayer);
						}
					}

					// Draw smoke/fire
					if (tile->getSmoke() && tile->isDiscovered(O_FLOOR))
					{
						drawSmokeFire(surface, tile, mapPosition, screenPosition, itX, itY, itZ, tileShade, cursorFadeOn);
					}

					//draw particle clouds on front of solder
					for (const Particle& p : getVaporParticle(tile, topLayer ? 3 : 1))
					{
						if (_k > 1 && p.isHdShot())
						{
							continue; // HD: the vapor of an energy shot with the classic shots (XP-000555)
						}
						if (softVapor)
						{
							// HD: a soft round puff at the particle's own place, fading smoothly (classic mode keeps the 2x2 pattern)
							const std::pair<int, int> o = p.getOffset16(_k);
							surface->drawVaporSoft(vaporScreenOriginX * 16 + o.first + _k * 16, vaporScreenOriginY * 16 + o.second + _k * 16, p.getSize(), _k, vaporTintSoft(p));
							continue;
						}
						int vaporX = vaporScreenOriginX + p.getOffsetX() * _k;
						int vaporY = vaporScreenOriginY + p.getOffsetY() * _k;
						auto transparetOffsets = vaporLut(p);

						surface->drawVapor(pixelMask, vaporX, vaporY, p.getSize(), transparetOffsets, vaporTint(p));
					}

					// Draw Path Preview
					if (_previewSettingArrows && tile->getPreview() != -1 && tile->isDiscovered(O_FLOOR))
					{
						if (itZ > 0 && tile->hasNoFloor(_save))
						{
							tmpSurface = _game->getMod()->getHdSurfaceSet("Pathfinding")->getFrame(11);
							if (tmpSurface)
							{
								surface->blit(tmpSurface, screenPosition.x, screenPosition.y + 2 * _k, 0, false, tile->getMarkerColor());
							}
						}
						tmpSurface = _game->getMod()->getHdSurfaceSet("Pathfinding")->getFrame(turnedDir(tile->getPreview()));
						if (tmpSurface)
						{
							blitPathArrow(surface, tmpSurface, screenPosition.x, screenPosition.y + tile->getTerrainLevel() * _k, tileColor, tile, mapPosition);
						}
					}

					{
						// Draw object
						tmpSurface = tile->getSprite(O_OBJECT);
						if (tmpSurface && !(turned && groupDrawn(_save->getTileIndex(mapPosition))))
						{
							// HD lab: an object on an edge of its tile goes with the edge
							TurnedObject placed = turned ? turnedObject(tile->getMapData(O_OBJECT)->getBigWall()) : TurnedObject{ tile->isBackTileObject(O_OBJECT), false, 0, 0 };
							if (!placed.back)
							{
								if (turned)
									tmpSurface = objectTurned(placed, tmpSurface);
								if (tile->getObstacle(O_OBJECT))
									surface->blit(tmpSurface, screenPosition.x + placed.dx, screenPosition.y + placed.dy - tile->getYOffset(O_OBJECT) * _k, obstacleShade, false, _nvColor);
								else
									surface->blit(tmpSurface, screenPosition.x + placed.dx, screenPosition.y + placed.dy - tile->getYOffset(O_OBJECT) * _k, tileShade, false, _nvColor);
							}
						}
						if (turned)
							drawGroupPieces(_save->getTileIndex(mapPosition), false, tileShade, obstacleShade);
					}
					// Draw cursor front
					if (!cursorLate && _cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons())
					{
						drawCursorFront(surface, tile, unit, screenPosition, itX, itY, itZ, explosiveReticle);
					}

					// Draw waypoints if any on this tile
					int waypid = 1;
					int waypXOff = 2 * _k;
					int waypYOff = 2 * _k;

					for (const auto& waypoint : _waypoints)
					{
						if (waypoint == mapPosition)
						{
							if (waypXOff == 2 * _k && waypYOff == 2 * _k)
							{
								tmpSurface = _game->getMod()->getHdSurfaceSet("CURSOR.PCK")->getFrame(7);
								surface->blit(tmpSurface, screenPosition.x, screenPosition.y, 0);
							}
							if (_save->getBattleGame()->getCurrentAction()->type == BA_LAUNCH || _save->getBattleGame()->getCurrentAction()->sprayTargeting)
							{
								_numWaypid->setValue(waypid);
								_numWaypid->setBordered(true); // OXCE, not configurable
								_numWaypid->draw();
								surface->blitClassic(_numWaypid, screenPosition.x + waypXOff, screenPosition.y + waypYOff, _k);

								waypXOff += (waypid > 9 ? 10 : 6) * _k; // OXCE
								if (waypXOff >= 26 * _k)
								{
									waypXOff = 2 * _k;
									waypYOff += 8 * _k;
								}
							}
						}
						waypid++;
					}
				}
			}
		}
	}
	// XP-000629: the cursor over the unseen cells, whole, both halves, in the dark (no light: as an unseen cell has)
	if (!lateCursor.empty())
	{
		if (_hdLightOn)
			_canvas->setLight(nullptr);
		for (const auto& late : lateCursor)
		{
			const Position& p = late.tile->getPosition();
			drawCursorBack(surface, late.tile->getUnit(), late.screen, p.z, explosiveReticle);
			drawCursorFront(surface, late.tile, late.tile->getUnit(), late.screen, p.x, p.y, p.z, explosiveReticle);
		}
	}
	if (hdSea && _hdSeaZ == endZ)
		hdDrawSea(surface, cameraPos, _hdSeaZ, true);
	// XP-000382: the near sides of the fence stand before the map's cells
	if (hdBorder && Options::oxceHdMapBorder == 2)
	{
		hdDrawMapBorder(surface, cameraPos, 1);
	}
	if (pathfinderTurnedOn)
	{
		drawPathPreview(surface, _numWaypid, beginX, endX, beginY, endY, beginZ, endZ, turned);
	}

	// what the mods show over the units, under the game's own arrow and numbers
	drawUnitMarks(surface);

	drawSelectedArrow(surface);

	// Draw the indicator number above the units seen directly by the selected unit
	drawUnitMarkers(surface);

	// gentle mode: where the reaction fire came from (drawn while the shot flies too, the cursor is off then)
	// HD render: the flight arc of what is aimed, on top of the map
	drawAimArc(surface);

	drawGentleArrows(surface);

	// Draw motion scanner arrows
	drawScannerArrows(surface);
	delete _numWaypid;

	// Draw craft deployment preview arrows
	drawDeployArrows(surface);

	// HD render (oxceHdBloodCloud, XP-000557): the clouds of blood under water, under the hits' own pictures
	hdDrawBloodClouds(surface);
	drawExplosions(surface);

	// HD render (Options::oxceHdWeather): the air of the weather over the whole map; the muzzle flashes shine through it
	if (hdWeather)
	{
		hdWeatherAir(surface);
	}

	// HD render: muzzle flashes, on their own clock (see hdMuzzle)
	drawMuzzleFlashes(surface);

	surface->unlock();
}

/**
 * Handles mouse presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mousePress(Action *action, State *state)
{
	InteractiveSurface::mousePress(action, state);
	// HD render: Ctrl + mouse wheel zooms the view in and out; the wheel alone goes on changing the level
	const Uint8 button = action->getDetails()->button.button;
	if ((button == SDL_BUTTON_WHEELUP || button == SDL_BUTTON_WHEELDOWN) && Options::oxceHdCtrlZoom && _game->isCtrlPressed() && zoomView(button == SDL_BUTTON_WHEELUP ? 1 : -1))
	{
		return;
	}
	_camera->mousePress(action, state);
}

/**
 * Handles mouse releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseRelease(Action *action, State *state)
{
	InteractiveSurface::mouseRelease(action, state);
	_camera->mouseRelease(action, state);
}

/**
 * Handles keyboard presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardPress(Action *action, State *state)
{
	InteractiveSurface::keyboardPress(action, state);
	_camera->keyboardPress(action, state);
}

/**
 * Handles map vision toggle mode.
 */

void Map::enableNightVision()
{
	_nightVisionOn = true;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleNightVision()
{
	_nightVisionOn = !_nightVisionOn;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleDebugVisionMode()
{
	_debugVisionMode = (_debugVisionMode + 1) % 3;
	_nightVisionOn = false;
	persistToggles();
}

void Map::persistToggles()
{
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleNightVision(_nightVisionOn);
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_save->setToggleNightVision(_nightVisionOn);
	}

	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleBrightness(_debugVisionMode);
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_save->setToggleBrightness(_debugVisionMode);
	}

	_save->setToggleBrightnessTemp(_debugVisionMode);
}

/**
 * Handles fade-in and fade-out shade modification
 * @param original tile/item/unit shade
 */

int Map::reShade(Tile *tile) const
{
	// when modders just don't know where to stop...
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			// Reaver's tests
			return tile->getShade() / 2;
		}
		// Meridian's debug helper
		return 0;
	}

	// no night vision
	if (_nvColor == 0)
	{
		return tile->getShade();
	}

	// already bright enough
	if ((tile->getShade() <= NIGHT_VISION_SHADE))
	{
		return tile->getShade();
	}

	// hybrid night vision (local)
	for (const auto* bu : *_save->getUnits())
	{
		if (bu->getFaction() == FACTION_PLAYER && !bu->isOut())
		{
			if (Position::distance2dSq(tile->getPosition(), bu->getPosition()) <= bu->getMaxViewDistanceAtDarkSquared())
			{
				return tile->getShade() > _fadeShade ? _fadeShade : tile->getShade();
			}
		}
	}

	// hybrid night vision (global)
	return std::min(+NIGHT_VISION_MAX_SHADE, tile->getShade());
}

int Map::reShadeMinimap(int maxShade) const
{
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			return maxShade / 2;
		}
		return 0;
	}

	if (_nvColor == 0)
	{
		return maxShade;
	}

	return std::min(+NIGHT_VISION_MAX_SHADE / 2, maxShade);
}

/**
 * Handles keyboard releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardRelease(Action *action, State *state)
{
	InteractiveSurface::keyboardRelease(action, state);
	_camera->keyboardRelease(action, state);
}

/**
 * Handles mouse over events on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseOver(Action *action, State *state)
{
	InteractiveSurface::mouseOver(action, state);
	_camera->mouseOver(action, state);
	// mouse comes in base-resolution coordinates, the map works in world (k times base) pixels
	_mouseX = (int)action->getAbsoluteXMouse() * _k;
	_mouseY = (int)action->getAbsoluteYMouse() * _k;
	setSelectorPosition(_mouseX, _mouseY);
}


/**
 * Sets the selector to a certain tile on the map.
 * @param mx mouse x position (world pixels).
 * @param my mouse y position (world pixels).
 */
void Map::setSelectorPosition(int mx, int my)
{
	int oldX = _selectorX, oldY = _selectorY;

	// the mouse is on the screen, the map is counted in the view (the battle view zoom)
	if (_viewWidth != getWidth() || _viewHeight != getHeight())
	{
		mx = (int)((long long)mx * _viewWidth / getWidth());
		my = (int)((long long)my * _viewHeight / getHeight());
	}
	_camera->convertScreenToMap(mx, my + _spriteHeight/4, &_selectorX, &_selectorY);

	// the aim sticks (ticket XP-000226): a tiny move of the mouse just over a tile's edge keeps the old tile,
	// it changes only once the mouse is STICK base pixels inside the new one
	if (oldX != _selectorX || oldY != _selectorY)
	{
		const int STICK = 2;
		const int d = STICK * _k;
		const int around[4][2] = { { d, 0 }, { -d, 0 }, { 0, d }, { 0, -d } };
		for (const auto &a : around)
		{
			int x, y;
			_camera->convertScreenToMap(mx + a[0], my + a[1] + _spriteHeight/4, &x, &y);
			if (x == oldX && y == oldY)
			{
				_selectorX = oldX;
				_selectorY = oldY;
				break;
			}
		}
	}

	if (oldX != _selectorX || oldY != _selectorY)
	{
		_redraw = true;
	}
}

/**
 * Is a shot of the player's own soldier on the picture (XP-000462)? In an unseen enemy's turn the picture is frozen unless
 * something the player sees happens; the reaction burst of his soldier is such a thing, but it lost its right to the live
 * picture after the first round: once the enemy it fired at is dead or out of view and the bullets fly over tiles that
 * are not seen, the flashes, the tracers and the soldier's aim froze and only the sound of the other rounds went on.
 */
bool Map::ownShotShown() const
{
	return _ownShot || (Sint32)(SDL_GetTicks() - _ownShotUntil) < 0;
}

/**
 * The picture's animation where the classic game stops it (XP-000097): needs the option and an HD drawing mode; the
 * classic drawing (mode 0) stays as it always was.
 */
bool Map::hdAnimWanted() const
{
	return Options::oxceHdAnimHidden && _canvas && _canvas->getHdMode() != HD_MODE_NEAREST;
}

/**
 * Hashes everything the picture draws from the battle except its animation (XP-000097): the tiles up to the level of the
 * frozen view (what is discovered and seen, the parts, smoke, fire, light, UFO doors open or shut, the items), the units
 * the player sees, the effects that could show an unseen place. Two equal values mean that a redraw shows nothing the frozen
 * picture does not show; only the frame of the animation (and the frames of the parts) differs.
 */
uint64_t Map::hiddenSignature() const
{
	uint64_t h = 1469598103934665603ULL;
	const auto mix = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ULL; };
	const int sizeX = _save->getMapSizeX(), sizeY = _save->getMapSizeY(), sizeZ = _save->getMapSizeZ();
	const int topZ = _camera->getShowAllLayers() ? sizeZ - 1 : std::min(sizeZ - 1, (int)_hiddenViewOffset.z);
	mix(sizeX); mix(sizeY); mix(topZ);
	for (int z = 0; z <= topZ; ++z)
	{
		for (int y = 0; y < sizeY; ++y)
		{
			for (int x = 0; x < sizeX; ++x)
			{
				Tile *tile = _save->getTile(Position(x, y, z));
				const uint64_t seen = (tile->isDiscovered(O_FLOOR) ? 1 : 0) | (tile->isDiscovered(O_WESTWALL) ? 2 : 0)
					| (tile->isDiscovered(O_NORTHWALL) ? 4 : 0) | (tile->getVisible() ? 8 : 0);
				mix(seen);
				if (!seen)
				{
					continue; // a black tile: nothing of it is drawn
				}
				mix((uint64_t)tile->getSmoke() | ((uint64_t)tile->getFire() << 8));
				for (int part = 0; part < O_MAX; ++part)
				{
					mix((uint64_t)(uintptr_t)tile->getMapData((TilePart)part));
					mix(tile->isUfoDoorOpen((TilePart)part) ? 1 : 0);
				}
				for (int layer = 0; layer < LL_MAX; ++layer)
				{
					mix((uint64_t)tile->getLight((LightLayers)layer));
				}
				const auto *items = tile->getInventory();
				mix(items->size());
				for (const BattleItem *item : *items)
				{
					mix((uint64_t)(uintptr_t)item);
					mix((uint64_t)item->getFuseTimer());
				}
			}
		}
	}
	for (const BattleUnit *bu : *_save->getUnits())
	{
		mix(bu->getVisible() ? 1 : 0);
		if (!bu->getVisible())
		{
			continue; // not drawn: where it is and what it does is not shown
		}
		const Position pos = bu->getPosition();
		mix(bu->getId()); mix(pos.x); mix(pos.y); mix(pos.z);
		mix(bu->getDirection()); mix(bu->getStatus()); mix(bu->isKneeled() ? 1 : 0); mix(bu->getFire());
	}
	// a shot in flight is drawn only where the tile it flies over is seen (_projectileInFOV) and a hit on a seen tile is
	// seen: neither shows what the frozen picture hides, so they no longer stop the animation (XP-000097, the tracer of an
	// unseen enemy's shot froze the smoke and the fire for its flight). What the picture could draw from an unseen
	// place is counted: a big explosion (it is drawn wherever it is) and one on a tile that is not seen (it is drawn
	// along with another that is in view); explosions are drawn at all only when one of them is in view (Map::draw)
	size_t unseenExplosions = 0, unseenLooseHits = 0;
	if (_explosionInFOV)
	{
		const auto unseen = [this](const Explosion *explosion)
		{
			if (explosion->isBig())
			{
				return true;
			}
			const Tile *at = _save->getTile(explosion->getPosition().toTile());
			return !at || !at->getVisible();
		};
		for (const Explosion *explosion : _explosions)
		{
			unseenExplosions += unseen(explosion) ? 1 : 0;
		}
		for (const auto &loose : _looseHits)
		{
			unseenLooseHits += unseen(loose.explosion) ? 1 : 0;
		}
	}
	mix(unseenExplosions);
	mix(unseenLooseHits);
	mix(_gentleShots.size());
	mix(HdFx::active(SDL_GetTicks()) ? 1 : 0);
	return h;
}

/**
 * The picture of an unseen enemy's turn is frozen (XP-000326): may this redraw draw the world live? Yes while the
 * signature of what the player has discovered is the one the picture froze with: the redraw then differs from the
 * frozen picture only in the animation (smoke, fire, lamps, doors that were opening). Looked at once a tick of the
 * picture's clock, not on every mouse move (but on every frame a shot, a hit or a flash is moving: the tracer would
 * go in steps of 100 ms); a change that is later undone lets the animation go on again.
 */
bool Map::hiddenPictureMayAnimate()
{
	const bool moving = _projectile || !_explosions.empty() || !_looseHits.empty() || HdFx::active(SDL_GetTicks());
	if (!hdAnimWanted() || (_hiddenAnimTick == _animTicks && !moving))
	{
		return false;
	}
	_hiddenAnimTick = _animTicks;
	return hiddenSignature() == _hiddenSig;
}

/**
 * Handles animating tiles. 8 Frames per animation.
 * @param redraw Redraw the battlescape?
 */
void Map::animate(bool redraw)
{
	if (_hdTestFrozen)
	{
		// HD render test: nothing moves until the frozen frame has been drawn
		return;
	}

	_save->nextAnimFrame();
	_animFrame = (_save->getAnimFrame() + _menuTicks) % 705600; // plus the frames the menus ran: the picture's clock does not go back
	++_animTicks;

	if (AiProbe::fast())
	{
		// nobody watches: only UFO doors keep their frames going - a door is open once its animation
		// reaches frame 7 (Tile::openDoor), so that is mechanics, everything else here is the picture
		for (int i = 0; i < _save->getMapSizeXYZ(); ++i)
		{
			Tile *t = _save->getTile(i);
			if (t->isUfoDoor(O_FLOOR) || t->isUfoDoor(O_WESTWALL) || t->isUfoDoor(O_NORTHWALL) || t->isUfoDoor(O_OBJECT))
			{
				t->animate();
			}
		}
		return;
	}

	// units hanging with no floor below fade their sway in, landed ones fade it out (hoverBob); mode 0 draws them still, as the classic game,
	// and so does vacuum: nothing to float in (XP-000318)
	if (Options::oxceHdHoverBob && _canvas->getHdMode() != HD_MODE_NEAREST && !hdVacuum())
	{
		for (const auto* bu : *_save->getUnits())
		{
			const bool hanging = bu->isFloating() && !bu->isOut() && bu->getStatus() != STATUS_COLLAPSING;
			auto it = _hoverFade.find(bu->getId());
			if (hanging)
			{
				if (it == _hoverFade.end())
					_hoverFade[bu->getId()] = 1;
				else if (it->second < HOVER_FADE_STEPS)
					++it->second;
			}
			else if (it != _hoverFade.end() && --it->second <= 0)
			{
				_hoverFade.erase(it);
			}
		}
	}
	else
	{
		_hoverFade.clear();
	}

	// random ambient sounds
	{
		if (!_save->getAmbienceRandom().empty())
		{
			_save->decreaseCurrentAmbienceDelay();
			if (_save->getCurrentAmbienceDelay() <= 0)
			{
				_save->resetCurrentAmbienceDelay();
				_save->playRandomAmbientSound();
			}
		}
	}

	// animate tiles
	for (int i = 0; i < _save->getMapSizeXYZ(); ++i)
	{
		_save->getTile(i)->animate();
	}

	animateVapor();

	// animate certain units (large flying units have a propulsion animation)
	for (auto* bu : *_save->getUnits())
	{
		const Position pos = bu->getPosition();

		// skip units that do not have position
		if (pos == TileEngine::invalid)
		{
			continue;
		}

		if (_save->getDepth() > 0)
		{
			bu->setFloorAbove(false);

			// make sure this unit isn't obscured by the floor above him, otherwise it looks weird.
			if (_camera->getViewLevel() > pos.z)
			{
				for (int z = std::min(_camera->getViewLevel(), _save->getMapSizeZ() - 1); z != pos.z; --z)
				{
					if (!_save->getTile(Position(pos.x, pos.y, z))->hasNoFloor(0))
					{
						bu->setFloorAbove(true);
						break;
					}
				}
			}
		}

		bu->breathe();
	}

	if (redraw) _redraw = true;
	// gentle mode: the reaction arrows go away on the picture clock, also while the battle is busy
	if (!_gentleShots.empty()) _redraw = true;
}

/**
 * The tick of the picture's animation and nothing else (XP-000097), for the time a menu is open over the battle: the
 * frame of the smoke, the fire, the lamps and the vapor, and a redraw. The ambient sounds, the UFO doors (their frames
 * are the game's: a door is open once its animation reaches frame 7) and the units are left to animate.
 */
void Map::animateDrawOnly()
{
	if (_hdTestFrozen || AiProbe::fast() || !hdAnimWanted())
	{
		return;
	}
	_animFrame = (_animFrame + 1) % 705600; // the span of SavedBattleGame::nextAnimFrame; the save's own frame is not touched
	_menuTicks = (_menuTicks + 1) % 705600;
	++_animTicks;
	for (int i = 0; i < _save->getMapSizeXYZ(); ++i)
	{
		_save->getTile(i)->animateDrawOnly();
	}
	animateVapor();
	_redraw = true;
}

/**
 * Animates the vapor particles of the map, one tick.
 */
void Map::animateVapor()
{
	// animate vapor
	for (auto i : Collections::rangeValueLess(_vaporParticles.size()))
	{
		auto& v = _vaporParticles[i];
		int posX = i % _camera->getMapSizeX();
		int posY = i / _camera->getMapSizeX();

		Collections::removeIf(
			v,
			[&](Particle& p)
			{
				if (p.animate())
				{
					Position tileOffset = p.updateScreenPosition();
					if (tileOffset != Position(0,0,0))
					{
						addVaporParticle(Position(posX,posY,0) + tileOffset, p);
						return true;
					}
					return false;
				}
				else
				{
					return true;
				}
			}
		);
	}

	// init vapor vector
	for (auto i : Collections::rangeValueLess(_vaporParticlesInit.size()))
	{
		auto& vi = _vaporParticlesInit[i];
		auto& vDest = _vaporParticles[i];
		if (vi.empty())
		{
			continue;
		}

		if (vDest.empty())
		{
			vi.swap(vDest);
		}
		else
		{
			vDest.insert(std::begin(vDest), std::begin(vi), std::end(vi));
		}


		Collections::removeAll(vi);
	}

	for (auto& tilePar : _vaporParticles)
	{
		if (tilePar.empty())
		{
			Collections::removeAll(tilePar);
		}
		else
		{
			std::sort(std::begin(tilePar), std::end(tilePar), [](const Particle& a, const Particle& b){ return a.getLayerZ() < b.getLayerZ(); });
		}
	}
}

/**
 * Draws the rectangle selector.
 * @param pos Pointer to a position.
 */
void Map::getSelectorPosition(Position *pos) const
{
	pos->x = _selectorX;
	pos->y = _selectorY;
	pos->z = _camera->getViewLevel();
}

/**
 * Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
 * @param unit Pointer to BattleUnit.
 * @param offset Pointer to the offset to return the calculation.
 */
UnitWalkingOffset Map::calculateWalkingOffset(const BattleUnit *unit) const
{
	UnitWalkingOffset result = { };

	int offsetX[8] = { 1, 1, 1, 0, -1, -1, -1, 0 };
	int offsetY[8] = { 1, 0, -1, -1, -1, 0, 1, 1 };
	int phase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
	int dir = unit->getMoveDirection(); // the step's, not the hull's (a unit backing up)
	int midphase = 4 + 4 * (dir % 2);
	int endphase = 8 + 8 * (dir % 2);
	int size = unit->getArmor()->getSize();

	result.ScreenOffset.x = 0;
	result.ScreenOffset.y = 0;

	if (size > 1)
	{
		if (dir < 1 || dir > 5)
			midphase = endphase;
		else if (dir == 5)
			midphase = 12;
		else if (dir == 1)
			midphase = 5;
		else
			midphase = 1;
	}
	if (unit->getVerticalDirection())
	{
		midphase = 4;
		endphase = 8;
	}
	else if ((unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING))
	{
		// the phases are the game's (when the unit changes tiles); the step on the screen is the view's (HD lab)
		const int screenDir = turnedDir(dir);
		if (phase < midphase)
		{
			result.ScreenOffset.x = phase * 2 * offsetX[screenDir] * _k;
			result.ScreenOffset.y = - phase * offsetY[screenDir] * _k;
		}
		else
		{
			result.ScreenOffset.x = (phase - endphase) * 2 * offsetX[screenDir] * _k;
			result.ScreenOffset.y = - (phase - endphase) * offsetY[screenDir] * _k;
		}
	}

	result.NormalizedMovePhase = endphase == 16 ? phase : phase * 2;

	// If we are walking in between tiles, interpolate it's terrain level.
	if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
	{
		const Position posCurr = unit->getPosition();
		const Position posDest = unit->getDestination();
		const Position posLast = unit->getLastPosition();
		if (phase < midphase)
		{
			int fromLevel = getTerrainLevel(posCurr, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posCurr.z > posDest.z)
			{
				// going down a level, so toLevel 0 becomes +24, -8 becomes  16
				toLevel += Position::TileZ*(posCurr.z - posDest.z);
			}
			else if (posCurr.z < posDest.z)
			{
				// going up a level, so toLevel 0 becomes -24, -8 becomes -16
				toLevel = -Position::TileZ*(posDest.z - posCurr.z) + abs(toLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
		else
		{
			// from phase 4 onwards the unit behind the scenes already is on the destination tile
			// we have to get it's last position to calculate the correct offset
			int fromLevel = getTerrainLevel(posLast, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posLast.z > posDest.z)
			{
				// going down a level, so fromLevel 0 becomes -24, -8 becomes -32
				fromLevel -= Position::TileZ*(posLast.z - posDest.z);
			}
			else if (posLast.z < posDest.z)
			{
				// going up a level, so fromLevel 0 becomes +24, -8 becomes 16
				fromLevel = Position::TileZ*(posDest.z - posLast.z) - abs(fromLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
	}
	else
	{
		result.TerrainLevelOffset = getTerrainLevel(unit->getPosition(), size);
	}
	result.ScreenOffset.y += result.TerrainLevelOffset * _k; // voxels to world pixels
	result.ScreenOffset += hoverBob(unit);
	return result;
}

/**
 * The sway of a unit hanging with no floor below. Drawing only: the unit's position, voxels and
 * line of fire stay where they are. In the air it is a quick shallow hover, in the water
 * (a battle with depth) a slow deep sway with a drift to the side. Each unit has its own phase,
 * so a flock does not bob in step. Measured in world pixels, so at k > 1 it moves by HD pixels.
 * @param unit The unit.
 * @return The offset to add on screen, zero for a unit standing on a floor.
 */
Position Map::hoverBob(const BattleUnit *unit) const
{
	auto it = _hoverFade.find(unit->getId());
	if (it == _hoverFade.end())
	{
		return Position();
	}
	constexpr double Tau = 6.283185307179586;
	const bool water = _save->getDepth() != 0;
	// periods in ticks divide the wrap of the animation frame (705600), so the sway never jumps
	const double period = water ? 24.0 : 8.0;
	const double amplitude = (water ? 2.0 : 1.0) * _k * it->second / HOVER_FADE_STEPS;
	const double t = _animFrame + unit->getId() * 7;
	Position offset;
	offset.y = (int)std::lround(amplitude * std::sin(Tau * t / period));
	if (water)
	{
		offset.x = (int)std::lround(1.0 * _k * it->second / HOVER_FADE_STEPS * std::sin(Tau * t / 48.0));
	}
	return offset;
}


/**
  * Terrainlevel goes from 0 to -24. For a larger sized unit, we need to pick the highest terrain level, which is the lowest number...
  * @param pos Position.
  * @param size Size of the unit we want to get the level from.
  * @return terrainlevel.
  */
int Map::getTerrainLevel(const Position& pos, int size) const
{
	int lowestlevel = 0;

	for (int x = 0; x < size; x++)
	{
		for (int y = 0; y < size; y++)
		{
			int l = _save->getTile(pos + Position(x,y,0))->getTerrainLevel();
			if (l < lowestlevel)
				lowestlevel = l;
		}
	}

	return lowestlevel;
}

/**
 * Sets the 3D cursor to selection/aim mode.
 * @param type Cursor type.
 * @param size Size of cursor.
 */
void Map::setCursorType(CursorType type, int size)
{
	// reset cursor indicator cache
	_cacheActiveWeaponUfopediaArticleUnlocked = -1;
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;

	_cursorType = type;
	if (_cursorType == CT_NORMAL)
		_cursorSize = size;
	else
		_cursorSize = 1;
}

/**
 * Gets the cursor type.
 * @return cursor type.
 */
CursorType Map::getCursorType() const
{
	return _cursorType;
}

/**
 * Puts a projectile sprite on the map.
 * @param projectile Projectile to place.
 */
void Map::setProjectile(Projectile *projectile)
{
	// XP-000462: the shot of the player's own soldier in an enemy's turn (reaction fire) stays on the picture for the rest
	// of the burst, whether or not the enemy is still seen and the bullet flies over a seen tile (picture only)
	const bool own = projectile && projectile->getActor() && projectile->getActor()->getFaction() == FACTION_PLAYER;
	if (_ownShot || own)
	{
		_ownShotUntil = SDL_GetTicks() + OWN_SHOT_HOLD_MS;
	}
	_ownShot = own;
	_projectile = projectile;
	if (projectile && HdGentle::smoothCamera())
	{
		_launch = true;
	}
	_gentleFlying = 0;
	if (projectile && HdGentle::on())
	{
		noteGentleShot(projectile);
	}
}

/**
 * Gets the current projectile sprite on the map.
 * @return Projectile or 0 if there is no projectile sprite on the map.
 */
Projectile *Map::getProjectile() const
{
	return _projectile;
}

/**
 * Add new vapor particle.
 * @param pos Tile position of particle.
 * @param particle Particle to add.
 */
void Map::addVaporParticle(Position pos, Particle particle)
{
	if (particle.getColor() == Particle::PlainSmokeColor)
	{
		// the plain grey smoke (XP-000301) has its own tint and table, no mod's table is needed
		if (!buildPlainSmokeLut())
		{
			return;
		}
	}
	else if ((int)(_transparencies->size()) < (particle.getColor() + 1) * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
	{
		return;
	}
	if (pos.x >= _camera->getMapSizeX() || pos.y >= _camera->getMapSizeY())
	{
		return;
	}
	if (pos.x < 0 || pos.y < 0)
	{
		return;
	}

	auto& v = _vaporParticlesInit[_camera->getMapSizeX() * pos.y + pos.x];

	// as there will usually be more than one Particle, we prepare more space
	if (v.capacity() < 64)
	{
		v.reserve(64);
	}

	v.push_back(particle);
}

/**
 * Get all vapor for tile.
 * @param tile current tile.
 * @param topLayer if tile is top visible layer, if true then will return particles belongs to upper tiles.
 * @return range of particles that should be drawn.
 */
Collections::Range<const Particle*> Map::getVaporParticle(const Tile* tile, int topLayer) const
{
	Position pos = tile->getPosition();
	auto& v = _vaporParticles[_camera->getMapSizeX() * pos.y + pos.x];
	int startZ = pos.z * Particle::LayerAccuracy + (topLayer & 1);
	int endZ = startZ + Particle::LayerAccuracy / 2;
	auto* s = std::partition_point(v.data(), v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < startZ; });
	auto* e = (topLayer & 2) ? v.data() + v.size() : std::partition_point(s, v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < endZ; });
	return Collections::Range{ s, e };
}

/**
 * Gets a list of explosion sprites on the map.
 * @return A list of explosion sprites.
 */
std::list<Explosion*> *Map::getExplosions()
{
	return &_explosions;
}

/**
 * Hands the explosion sprites over to the loose hits (Options::oxceHdLooseHits): no battle state waits
 * for them, think plays them on at their own frame time. The fast bench draws nothing, there they just go.
 * @param frameMs Time of one frame, ms.
 */
void Map::loosenExplosions(int frameMs)
{
	const Uint32 now = SDL_GetTicks();
	for (auto *explosion : _explosions)
	{
		if (AiProbe::fast())
		{
			delete explosion;
		}
		else
		{
			// the frame shown now has had its time while the battle state waited a step: the next one is due
			_looseHits.push_back({ explosion, (Uint32)frameMs, now });
		}
	}
	_explosions.clear();
}

/**
 * Gets the pointer to the camera.
 * @return Pointer to camera.
 */
Camera *Map::getCamera()
{
	return _camera;
}

/**
 * Shakes the drawn map: a stronger or longer shake already going on is kept. Picture only - the camera
 * itself does not move, nothing of the battle reads it.
 * @param amp The largest offset, screen pixels.
 * @param ms How long, ms of the picture clock.
 */
void Map::shake(int amp, Uint32 ms)
{
	const Uint32 now = SDL_GetTicks();
	const Uint32 left = _shakeMs && now - _shakeStart < _shakeMs ? _shakeMs - (now - _shakeStart) : 0;
	if (amp <= 0 || (left >= ms && _shakeAmp >= amp))
		return;
	_shakeStart = now;
	_shakeMs = std::max(ms, left);
	_shakeAmp = std::max(amp, left ? _shakeAmp : 0);
	_redraw = true;
}

/**
 * The offset of the shake now: a jolt every 40 ms by a fixed pattern (no random numbers), fading out to the end.
 */
Position Map::shakeOffset(Uint32 now) const
{
	if (!_shakeMs || now - _shakeStart > _shakeMs)
		return Position(0, 0, 0);
	static const int JOLTS[8][2] = { { 1, 0 }, { -1, 1 }, { 0, -1 }, { 1, 1 }, { -1, 0 }, { 0, 1 }, { 1, -1 }, { -1, -1 } };
	const Uint32 t = now - _shakeStart;
	const int amp = (int)std::lround(_shakeAmp * (double)(_shakeMs - t) / _shakeMs);
	const int *j = JOLTS[(t / 40) % 8];
	return Position(j[0] * amp, j[1] * amp, 0);
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollMouse()
{
	_camera->scrollMouse();
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollKey()
{
	_camera->scrollKey();
}

/**
 * Modify the fade shade level if fade's in progress.
 */
void Map::fadeShade()
{
	bool hold = SDL_GetKeyState(NULL)[Options::keyNightVisionHold];
	if ((_nightVisionOn && !hold) || (!_nightVisionOn && hold))
	{
		_nvColor = Options::oxceNightVisionColor;
		_save->setToggleNightVisionTemp(true);
		_save->setToggleNightVisionColorTemp(_nvColor);
		if (_fadeShade > NIGHT_VISION_SHADE) // 0 = max brightness
		{
			--_fadeShade;
		}
	}
	else
	{
		if (_nvColor != 0)
		{
			if (_fadeShade < _save->getGlobalShade())
			{
				// gradually fade away
				++_fadeShade;
			}
			else
			{
				// and at the end turn off night vision
				_nvColor = 0;
				_save->setToggleNightVisionTemp(false);
				_save->setToggleNightVisionColorTemp(0);
			}
		}
	}
}

/**
 * Gets a list of waypoints on the map.
 * @return A list of waypoints.
 */
std::vector<Position> *Map::getWaypoints()
{
	return &_waypoints;
}

/**
 * Sets mouse-buttons' pressed state.
 * @param button Index of the button.
 * @param pressed The state of the button.
 */
void Map::setButtonsPressed(Uint8 button, bool pressed)
{
	setButtonPressed(button, pressed);
}

/**
 * Sets the unitDying flag.
 * @param flag True if the unit is dying.
 */
void Map::setUnitDying(bool flag)
{
	_unitDying = flag;
}

/**
 * Updates the selector to the last-known mouse position.
 */
void Map::refreshSelectorPosition()
{
	setSelectorPosition(_mouseX, _mouseY);
}

/**
 * Special handling for setting the height of the map viewport.
 * @param height the new base screen height.
 */
void Map::setHeight(int height)
{
	Surface::setHeight(height * _k);
	const int visibleBase = height - _iconHeight;
	_visibleBase = visibleBase;
	createCanvas(); // the view's visible height (_visibleMapHeight) with it
	_message->setHeight((visibleBase < 200)? visibleBase : 200);
	_message->setY((visibleBase - _message->getHeight()) / 2);
}

/**
 * Special handling for setting the width of the map viewport.
 * @param width the new base screen width.
 */
void Map::setWidth(int width)
{
	int dX = width - getWidth() / _k;
	Surface::setWidth(width * _k);
	createCanvas();
	_message->setX(_message->getX() + dX / 2);
}

/**
 * Get the hidden movement screen's vertical position.
 * @return the vertical position of the hidden movement window.
 */
int Map::getMessageY() const
{
	return _message->getY();
}

/**
 * Get the icon height.
 */
int Map::getIconHeight() const
{
	return _iconHeight;
}

/**
 * Get the icon width.
 */
int Map::getIconWidth() const
{
	return _iconWidth;
}

/**
 * Returns the angle(left/right balance) of a sound effect,
 * based off a map position.
 * @param pos the map position to calculate the sound angle from.
 * @return the angle of the sound (280 to 440).
 */
int Map::getSoundAngle(const Position& pos) const
{
	int midPoint = _viewWidth / 2;
	Position relativePosition;

	_camera->convertMapToScreen(pos, &relativePosition);
	// cap the position to the screen edges relative to the center,
	// negative values indicating a left-shift, and positive values shifting to the right.
	relativePosition.x = Clamp((relativePosition.x + _camera->getMapOffset().x) - midPoint, -midPoint, midPoint);

	// convert the relative distance to a relative increment of an 80 degree angle
	// we use +- 80 instead of +- 90, so as not to go ALL the way left or right
	// which would effectively mute the sound out of one speaker.
	// since Mix_SetPosition uses modulo 360, we can't feed it a negative number, so add 360 instead.
	return 360 + (relativePosition.x / (midPoint / 80.0));
}

/**
 * Reset the camera smoothing bool.
 */
void Map::resetCameraSmoothing()
{
	_smoothingEngaged = false;
}

/**
 * Set the "explosion flash" bool.
 * @param flash should the screen be rendered in EGA this frame?
 */
void Map::setBlastFlash(bool flash)
{
	_flashScreen = flash;

	// Meridian: no frikin flashing!!
	_flashScreen = false;
}

/**
 * Checks if the screen is still being rendered in EGA.
 * @return if we are still in EGA mode.
 */
bool Map::getBlastFlash() const
{
	return _flashScreen;
}

/**
 * Resets obstacle markers.
 */
void Map::resetObstacles(void)
{
	for (int z = 0; z < _save->getMapSizeZ(); z++)
		for (int y = 0; y < _save->getMapSizeY(); y++)
			for (int x = 0; x < _save->getMapSizeX(); x++)
			{
				Tile *tile = _save->getTile(Position(x, y, z));
				if (tile) tile->resetObstacle();
			}
	_showObstacles = false;
}

/**
 * Enables obstacle markers.
 */
void Map::enableObstacles(void)
{
	_showObstacles = true;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
		_obstacleTimer->start();
	}
}

/**
 * Disables obstacle markers.
 */
void Map::disableObstacles(void)
{
	_showObstacles = false;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
	}
}

}
