#pragma once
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
#include "../Engine/InteractiveSurface.h"
#include "../Engine/HdCanvas.h"
#include "../Engine/HdWeather.h"
#include "../Engine/Options.h"
#include "../Engine/Collections.h"
#include "../Engine/Unicode.h"
#include "../Mod/MapData.h"
#include "Position.h"
#include "Particle.h"
#include <array>
#include <deque>
#include <map>
#include <vector>
#include <string>
#include <tuple>
#include <unordered_map>

namespace OpenXcom
{

class SavedBattleGame;
class Surface;
class SurfaceSet;
class BattleUnit;
class BattleItem;
class Projectile;
class Explosion;
class BattlescapeMessage;
class Camera;
class Timer;
class Text;
class Tile;
class UnitSprite;
class NumberText;
class HdCanvas;
class HdTurn;
class HdTurnGroups;
struct HdClassicShot;
class ItemSprite;

enum CursorType { CT_NONE, CT_NORMAL, CT_AIM, CT_PSI, CT_WAYPOINT, CT_THROW };
enum TilePart : int;

/**
 * Helper class that returns all important data about the unit movement
 */
struct UnitWalkingOffset
{
	Position ScreenOffset;
	int NormalizedMovePhase;
	int TerrainLevelOffset;
};

/**
 * Interactive map of the battlescape.
 */
class Map : public InteractiveSurface
{
private:
	static const int SCROLL_INTERVAL = 15;
	static const int FADE_INTERVAL = 23;
	static const int NIGHT_VISION_SHADE = 4;
	static const int NIGHT_VISION_MAX_SHADE = 8;
	static const int BULLET_SPRITES = 35;
	static const int UNIT_MARKER_MAX = 10;
	/// Original tile sprite size the map geometry was designed around.
	static const int BASE_SPRITE_WIDTH = 32;
	static const int BASE_SPRITE_HEIGHT = 40;
	Timer *_scrollMouseTimer, *_scrollKeyTimer, *_obstacleTimer;
	Timer *_fadeTimer;
	int _fadeShade;
	bool _nightVisionOn;
	int _debugVisionMode;
	int _nvColor;
	Game *_game;
	SavedBattleGame *_save;
	bool _isTFTD;
	Surface *_arrow;
	/// The indicators over a body on the floor, each as its animation phases (one when the HD mod ships none).
	std::vector<Surface*> _stunIndicator, _woundIndicator, _burnIndicator, _shockIndicator;
	bool _anyIndicator, _isAltPressed, _isCtrlPressed;
	int _spriteWidth, _spriteHeight;
	/// HD render scale k = _spriteWidth / 32: the map surface and all screen offsets are k times the base resolution.
	int _k;
	/// HD render: the battle view zoom (Ctrl + mouse wheel), an index into the zoom table. The canvas is the
	/// map's size divided by the zoom and reaches the screen scaled: the view takes in more or less of the
	/// map, the tiles and everything the game counts stay as they are. Picture only, 32-bit display only.
	int _zoomStep;
	/// The view the canvas, the camera and every place on the map are counted in, world pixels (the map's
	/// size at the zoom 100 %).
	int _viewWidth, _viewHeight;
	/// The part of the screen above the icons, base pixels: the view's part (_visibleMapHeight) follows it.
	int _visibleBase;
	/// While the view is zoomed, the hidden movement message goes to a canvas of the map's own size (it is
	/// laid out on the screen), so it reaches the screen unscaled.
	HdCanvas *_messageCanvas = nullptr;
	bool _messageApart = false;
	/// Works out the view size for the map's size and the zoom.
	void updateViewSize();
	/// Base-resolution scratch surface used to draw the hidden movement message before scaling it.
	Surface *_messageScratch;
	/// true while the canvas holds the hidden movement message and not the terrain
	bool _messageOnCanvas;
	/// The canvas all battlescape drawing goes to (classic 8-bit surface or the true-color world).
	HdCanvas *_canvas;
	/// HD render: floors with pack variants are drawn by the ground pattern (option oxceHdGroundVariants).
	bool _hdGroundVariants;
	/// The seed of this battle's ground pattern (from the map blocks: the same battle keeps its look after a load).
	Uint32 groundSeed() const;
	/// HD render: addressed wall frames draw the picture of their cell from the SCC field (option oxceHdTerrainAddress).
	bool _hdTerrainAddress;
	HdWallField _wallField;
	/// Test hooks of the addressing (OXCE_HD_ADDRESS_OBSTACLE, OXCE_HD_ADDRESS_RELOAD): frames drawn so far.
	int _addressTestFrames = 0;
	void addressTestReload();
	/// HD light: the light field of the tile being drawn, per-frame shade cache, and whether the field is in use this frame.
	HdLight _hdLight;
	std::vector<Sint8> _hdShadeCache;
	/// HD light: the light color of a tile (3 floats a tile, the first < 0 = not computed yet), per frame like the shade cache.
	std::vector<float> _hdTintCache;
	bool _hdLightOn = false;
	int _selectorX, _selectorY;
	int _mouseX, _mouseY;
	CursorType _cursorType;
	int _cursorSize;
	int _cacheActiveWeaponUfopediaArticleUnlocked; // -1 = unknown, 0 = locked, 1 = unlocked
	bool _cacheIsCtrlPressed;
	Position _cacheCursorPosition;
	int _cacheHasLOS; // -1 = unknown, 0 = no LOS, 1 = has LOS
	int _animFrame;
	/// the picture's frames added while a menu was open (animateDrawOnly): the save's own frame stood still; not saved (XP-000442)
	int _menuTicks = 0;
	std::unordered_map<int, int> _hoverFade; // unit id -> 1..HOVER_FADE_STEPS, how far the sway of a hanging unit has faded in
	/// HD render (option oxceHdUnitShadow): the shadows of the units hanging with no floor, laid on the first floor below -
	/// the pieces each floor tile draws after its floor (by tile index), gathered anew every frame (Map::hdGatherFlierShadows).
	std::unordered_map<int, std::vector<const HdFrame*>> _hdFlierShadows;
	void hdGatherFlierShadows(const Position &cameraPos, int endZ);
	/// HD render (option oxceHdFlashLight, docs/research/hd-flash-light-2026-10-30.md): a light of a combat effect drawn this
	/// frame - an explosion, a hit, a muzzle flash - with its strength and colour taken from the frame of its clip.
	struct HdFlash
	{
		Position voxel;          ///< where it shines from
		float radius = 0;        ///< reach, voxels
		float strength = 0;      ///< 0..1 at the source
		float rgb[3] = { 1, 1, 1 };
	};
	/// Which of the nine light nodes of the cells around a flash it sees (bit per node), by LOFT: the box of cells
	/// [origin, origin + size), made on the workers when a flash at that voxel first shines, kept while it does.
	struct HdFlashSight
	{
		Position origin, size;
		std::vector<Uint16> bits;
		bool used = false;
	};
	std::vector<HdFlash> _hdFlashes;
	std::map<std::tuple<int, int, int>, HdFlashSight> _hdFlashSight;
	void hdGatherFlashLights();
	void hdAddFlash(const Position &voxel, const HdFrame &frame);
	void hdAddFlashLit(const Position &voxel, double area, const double rgb[3]);
	/// Does the line from voxel `from` to `to` pass a solid voxel of the map (floor, walls, object; an open UFO door
	/// lets it through)? The first `skip` steps and the object of cell `target` are not counted.
	bool hdLoftBlocked(const Position &from, const Position &to, int skip, const Position &target) const;
	/// The nine light nodes of cell `pos` the flash at `voxel` sees, as bits (node 0 = bit 0); all of them without LOFT.
	Uint16 hdFlashNodes(const Position &voxel, const Position &pos) const;
	/// The flashes' light added into the field of the tile being drawn (after updateHdLight built it).
	void hdAddFlashLight(const Position &pos, HdLight &light);
	Projectile *_projectile;
	bool _followProjectile;
	bool _projectileInFOV;
	std::list<Explosion *> _explosions;
	/// Loose hits (Options::oxceHdLooseHits): bullet hit sprites no battle state waits for, each with its frame time
	/// and when its next frame is due (picture clock); drawn with the others, animated in think
	struct LooseHit { Explosion *explosion; Uint32 frameMs, next; };
	std::vector<LooseHit> _looseHits;
	std::vector<std::vector<Particle>> _vaporParticlesInit;
	std::vector<std::vector<Particle>> _vaporParticles;
	bool _explosionInFOV, _launch;
	/// Options::oxceHdHiddenMap: the camera offset of the last frame the map was shown with; an unseen enemy's
	/// turn draws the map from there, whatever the camera does meanwhile
	Position _hiddenViewOffset;
	bool _hiddenViewValid = false;
	/// The unseen enemy's turn has drawn its picture: the frames after it keep the canvas as it is (XP-000326).
	bool _hiddenFrozen = false;
	/// Options::oxceHdAnimHidden (XP-000097): what the frozen picture may show again. The signature of what the player has
	/// discovered but does not see, as it was when the picture froze; the picture animates again on every animation tick
	/// at which the signature is still the same. _animTicks counts the ticks of the picture's clock, _hiddenAnimTick
	/// is the tick the signature was last compared at (once a tick, not on every mouse move).
	uint64_t _hiddenSig = 0;
	unsigned _animTicks = 0, _hiddenAnimTick = 0;
	/// XP-000462: a shot of the player's own soldier (reaction fire in an unseen enemy's turn) is in flight, or ended less
	/// than OWN_SHOT_HOLD_MS ago (the hit, the next round of the burst): the picture draws it, it is not frozen away
	static constexpr Uint32 OWN_SHOT_HOLD_MS = 800;
	bool _ownShot = false;
	Uint32 _ownShotUntil = 0;
	bool ownShotShown() const;
	/// What the picture shows of the battle besides its animation (tile contents, smoke, fire, light, doors, items,
	/// visible units, shots in flight), hashed; the same value = a redraw shows nothing new.
	uint64_t hiddenSignature() const;
	/// The frozen picture of an unseen enemy's turn: does the world still match it, so that it can be drawn live again?
	bool hiddenPictureMayAnimate();
	/// The animation of the vapor particles, one tick (a part of animate)
	void animateVapor();
	/// The shake of the drawn map (shake): its start on the picture clock, length and largest offset.
	Uint32 _shakeStart = 0, _shakeMs = 0;
	int _shakeAmp = 0;
	/// The offset of the shake at this moment, (0, 0) when there is none.
	Position shakeOffset(Uint32 now) const;
	BattlescapeMessage *_message;
	Camera *_camera;
	int _visibleMapHeight;
	std::vector<Position> _waypoints;
	bool _unitDying, _smoothCamera, _smoothingEngaged, _flashScreen;
	int _bgColor;
	bool _previewSettingArrows, _previewSettingTu, _previewSettingEnergy;
	Text *_txtAccuracy;
	NumberText *_numUnitMarker;
	Text *_txtUnitMark;
	const BattleUnit *_unitMarkerUnit[UNIT_MARKER_MAX];
	Uint8 _unitMarkerColor[UNIT_MARKER_MAX];
	/// HD interface: the hit chance at the cursor and the numbers over the units seen are not baked into the
	/// canvas (it reaches the screen scaled, and the pixel digits with it) - they are kept here, in canvas
	/// pixels, and drawn with the interface's TrueType font on top of the map in blit(). Picture only.
	struct HdLabel
	{
		UString text;
		int x = 0, y = 0;
		bool tag = false;
		Uint32 face = 0, back = 0, edge = 0;
		float cap = 0.0f;       ///< text only: the capitals' height (0 = the small font's), (x, y) = its top
		bool centre = false;    ///< text only: x is the text's centre
		float weight = 1.0f;    ///< text with a cap, a tag or the small font's text: the strokes' weight against the usual (1 = as the font draws them)
		float scale = 1.0f;     ///< a tag or the small font's text (no cap): the size against the usual (1 = as it was drawn before the option)
	};
	std::vector<HdLabel> _hdLabels;
	bool _hdLabelsOn = false;
	/// Are the labels drawn by the HD interface (its modern skin with the TrueType fonts)?
	bool hdLabelsWanted() const;
	/// The backdrop's middle color 0xRRGGBB from the mod's table hd/backdrop.txt for this battle's terrain or mission, -1: none.
	int hdBackdropRgb();
	int hdBackdropFind();
	int _hdBackdropRgb = -2; ///< hdBackdropRgb once found (-2: not looked yet)
	/// Is the battle's environment in the mod's table hd/vacuum.txt (no backdrop gradient, no hover bob there)?
	bool hdVacuum();
	int _hdVacuum = -1; ///< hdVacuum once looked (-1: not looked yet)
	/// Options::oxceHdWeather: the battle's weather (HdWeather), picked once a battle from the mod's table hd/weather.txt and
	/// what the save already holds; the fields of the frame (distance from the own units, open sky, windows of the veil).
	void hdWeatherPick();
	bool hdWeatherOn(HdCanvas *surface);
	void hdWeatherFields();
	void hdWeatherGround(HdCanvas *surface, Tile *tile, const Position &mapPos, const Position &screenPos, int shade);
	void hdWeatherAir(HdCanvas *surface);
	bool _hdWeatherPicked = false;
	HdWeather::Kind _hdWeatherKind = HdWeather::CLEAR;
	Uint32 _hdWeatherSeed = 0;
	int _hdWeatherTurn = -1;
	float _hdWeatherPower = 1;
	HdWeather::Ground _hdWeatherGround;
	HdWeather::Scene _hdWeatherScene;
	std::vector<float> _hdWeatherDist, _hdWeatherSky, _hdWeatherWindow, _hdWeatherSeen;
	/// The columns the player has discovered [y * w + x] (once discovered, always).
	std::vector<Uint8> _hdWeatherKnown;
	/// The highest level with a floor in every column of the view [y * w + x]: what stands lower is under a roof.
	std::vector<int> _hdWeatherTop;
	Uint32 _hdWeatherLastDraw = 0;
	/// The running mean of a map frame with the weather, ms: on a slow processor the weather moves at fewer frames a second
	/// (Map::think), so that it takes no more than about a third of the time.
	double _hdWeatherCostMs = 0;
	/// The weather is drawn in this frame (hdWeatherOn).
	bool _hdWeatherFrameOn = false;
	/// What the weather carries (HdWeatherExtras.cpp): the tumbleweeds of this frame (drawn on the ground level in the tiles'
	/// pass, before the units), the twisters and the bolt (over the air), the sound (Map::think).
	void hdWeatherRolls();
	void hdWeatherRollsAt(HdCanvas *surface, const Position &mapPos, const Position &screenPos, int shade);
	void hdWeatherOver(HdCanvas *surface);
	void hdWeatherHear();
	static bool hdWeatherClear(void *ctx, float fromU, float fromV, float u, float v);
	static bool hdWeatherOpen(void *ctx, float u, float v);
	static bool hdWeatherSpot(void *ctx, float px, float py);
	static float hdWeatherAway(void *ctx, float u, float v);
	bool hdWeatherFree(int x, int y);
	float hdWeatherStand(float u, float v, float &lift);
	HdWeather::Biome _hdWeatherBiome = HdWeather::B_NONE;
	HdWeather::Extras _hdWeatherExtras;
	HdWeather::Roll _hdWeatherRoll[HdWeather::ROLLS];
	int _hdWeatherRollCount = 0;
	/// The tile each tumbleweed is drawn in (its front-most tile), [i] for _hdWeatherRoll[i].
	int _hdWeatherRollTile[HdWeather::ROLLS] = {};
	/// For the sound: the tumbleweeds and dust devils of the last frame, how much of the tornado shows, new ones since.
	std::vector<Uint32> _hdWeatherSeenIds;
	float _hdWeatherTornadoSeen = 0;
	int _hdWeatherNewRolls = 0, _hdWeatherNewDevils = 0;
	float _hdWeatherRollPan = 0, _hdWeatherDevilPan = 0;
	/// Options::oxceHdBeyondEdge (XP-000263): the ground beyond the map's edge, under the map, at the canvas of HD scale above 1.
	void hdDrawBeyondEdge(HdCanvas *surface, const Position &cameraPos);
	/// The commonest floor of the map's outer band on the ground level, found once a battle: the cells beyond the edge take it
	/// where the cell they mirror is not discovered yet (the mirror shows no floor the player has not seen).
	struct HdGhostFloor { SurfaceRaw<const Uint8> sprite; int yOffset = 0; int count = 0; };
	std::vector<HdGhostFloor> _hdGhostFloors;
	/// The floors of the ground level as the battle began (XP-000263), a cell of the map each, found once with _hdGhostFloors:
	/// kind 0 no floor (a hole), 1 the floor is not known (a damage - the scorched earth, a debris - a room over it, a rare floor
	/// of the band: the ghost floor goes there), 2 the floor is `data`. Memory of the picture only, not saved.
	/// `low` (XP-000398): the cell's object when it is a low one (see hdLowObject), which the mirror shows beyond the edge too.
	struct HdSnapFloor { const MapData *data = nullptr; Uint8 kind = 0; const MapData *low = nullptr; };
	std::vector<HdSnapFloor> _hdFloorSnap;
	/// Options::oxceHdBeyondEdge (XP-000398): is the map part a low object (a bush, grass, a stone, a log - not higher than half a
	/// cell by its LOFT, not the ground's own relief, not a tall picture)? 1 low, 2 tall (a tree, a wall), 3 relief (a slope, a
	/// hill), 4 a tall picture of a low LOFT, 5 a prop of a set without floors (crates, barrels). Made once for a part and kept.
	Uint8 hdLowObject(const MapData *part);
	std::unordered_map<const MapData*, Uint8> _hdLowParts;
	/// The veils of the backdrop's colour over the far cells (by colour and opacity), kept while the battle's map lives.
	std::unordered_map<unsigned long long, HdFrame> _hdHazeFrames;
	int _hdGhostState = -1;  ///< -1: floors not looked yet, 0: none (no ground level to go on), 1: _hdGhostFloors are there
	/// XP-000572: the level of the open sea of the map (-2 not looked yet, -1 none) and its commonest sea cells, most common first
	int _hdSeaZ = -2;
	std::vector<Tile*> _hdSeaTiles;
	std::vector<char> _hdSeaEdge; // XP-000591: by the map's cell, is open sea near it on the water's level (only the edge's are read)
	/// Options::oxceHdBeyondLook 1: the floor of a palette sprite in greys (made once, kept while the battle's map lives), nullptr if it cannot be made.
	const HdFrame *hdGrayFloor(HdCanvas *surface, SurfaceRaw<const Uint8> sprite);
	std::unordered_map<const void*, HdFrame> _hdGrayFrames;
	/// HD render (option oxceHdItemShadow): the shadow of an item lying on the floor, by the HD frame it is drawn with (kept while the battle's map lives).
	const HdFrame *hdItemShadow(HdCanvas *surface, SurfaceRaw<const Uint8> sprite);
	std::unordered_map<const HdFrame*, HdFrame> _hdItemShadows;
	/// HD render (option oxceHdBloodSteps, XP-000421): bloody soles on the floor. Picture only: the Map keeps them, not the units, the tiles or the
	/// save (a loaded battle has none); the tracks follow each unit's steps (by unit id), the soles stand by tile index (at most HD_STEP_MAX).
	/// A tile keeps several prints (HD_STEP_PER_TILE at most, the oldest goes first); `pattern` is the look of the print among HD_STEP_PATTERNS, picked by
	/// a hash of the tile, the turn, the unit and its step (never the battle's random numbers); `kind` HD_STEP_DROPS: the drops of a wounded unit on the move.
	struct HdStepTrack { Position last; bool seen = false; int left = 0; int rgb = 0; int foot = 0; Uint32 count = 0; };
	struct HdStep { int dx, dy, variant, kind, rgb, turn; Uint32 seq; int pattern; };
	std::unordered_map<int, HdStepTrack> _hdStepTracks;
	std::unordered_map<int, std::vector<HdStep>> _hdSteps;
	std::deque<std::pair<int, Uint32>> _hdStepOrder;
	size_t _hdStepCount = 0;
	Uint32 _hdStepSeq = 0;
	int _hdStepTurn = -1, _hdStepLifeSeen = -1;
	std::map<unsigned long long, HdFrame> _hdStepFrames;
	/// HD render (option oxceHdSnowTracks, XP-000563): the dents of the steps in snow, the same picture-only way: own store (own caps), they last three turns.
	std::unordered_map<int, std::vector<HdStep>> _hdSnowSteps;
	std::deque<std::pair<int, Uint32>> _hdSnowOrder;
	size_t _hdSnowCount = 0;
	/// Is the floor of `tile` snow by its picture (the HD frame of its floor sprite: mostly white-grey)? Found once for each floor sprite and kept
	/// (by the sprite's buffer); the name of a floor's set does not tell: the snow sets have dirt, ice-water and wooden floors, and the others white ones.
	bool hdSnowFloor(const Tile *tile);
	std::unordered_map<const void*, bool> _hdSnowFloors;
	/// Watches the steps of the units (before a frame is drawn) and lays the soles.
	void hdObserveSteps();
	/// HD render (option oxceHdBloodCloud, XP-000557): under water the blood of a hit on flesh is a small see-through cloud (puffs of HdSmoke in the
	/// creature's blood colour) that spreads and melts away by the clock of real time, and goes at the end of the turn at the latest. Picture only: the
	/// Map keeps the clouds (not the tiles, not the save, not the game's smoke); `stamp` is the turn and the side the cloud was born in.
	struct HdBloodCloud { Position voxel; int rgb; int stamp; Uint32 born; unsigned int seed; };
	std::vector<HdBloodCloud> _hdBloodClouds;
	/// The hits drawn on the last frame and the frame each was at (a new hit at an old address is at an earlier frame).
	std::vector<std::pair<const Explosion*, int>> _hdCloudSeen;
	/// Notes the clouds of the hits that are drawn now (once for each hit), drawn in hdDrawBloodClouds.
	void hdNoteBloodCloud(const Explosion *explosion, std::vector<std::pair<const Explosion*, int>> &now);
	void hdDrawBloodClouds(HdCanvas *surface);
	/// Puts one print on tile `index` (the oldest of the tile or of the map goes when there are too many).
	void hdLayStep(int index, const HdStep &step);
	/// The same for the snow (own store, own caps).
	void hdLaySnow(int index, const HdStep &step);
	/// The print frame (floor diamond, 32k x 16k) for a step by (dx, dy): `variant` 0/1 the left or right foot of a one-tile unit, 2..5 the quarter of a
	/// 2x2 body (for drops 0 light, 1 heavy); `kind` the look (HdFx::Track, or HD_STEP_DROPS), colour `rgb`, fading `tier` (0 fresh .. 2 old), `pattern` one of
	/// HD_STEP_PATTERNS looks (0 the plain print, the others turned, shifted, a bit larger or smaller and worn in places).
	const HdFrame &hdStepFrame(int dx, int dy, int variant, int kind, int rgb, int tier, int pattern);
	/// HD render: the shade of the corners on the floor (option oxceHdFloorAo), see Map::hdFloorAo.
	struct HdAoShape { Uint16 rows[16]; float weight; int count; bool valid; bool ground; };
	static const int HD_AO_PARTS = 27;
	struct HdAoCell { const MapData *parts[HD_AO_PARTS]; const HdFrame *frame; bool built; };
	const HdFrame *hdFloorAo(Tile *tile, const Position &pos);
	const HdAoShape &hdAoShape(const MapData *part);
	std::unordered_map<const MapData*, HdAoShape> _hdAoShapes;
	std::vector<HdAoCell> _hdAoCells;
	std::unordered_map<std::string, HdFrame> _hdAoFrames;
	int _hdAoK = 0;
	bool _hdAoFull = false;
	/// the time spent making the grids and frames this battle (reported when the map goes)
	double _hdAoBuildMs = 0;
	/// Options::oxceHdMapBorder (XP-000380, XP-000382): the line or the fence along the map's edge. Pass 0 goes under the map's
	/// cells (the line, the two far sides of the fence), pass 1 over them (the two near sides of the fence).
	void hdDrawMapBorder(HdCanvas *surface, const Position &cameraPos, int pass);
	std::unordered_map<unsigned long long, HdFrame> _hdBorderFrames;
	/// The hit chance text as it stands in _txtAccuracy, at canvas (x, y): baked, or kept for the HD interface.
	void drawAccuracy(HdCanvas *canvas, int x, int y);
	SurfaceSet *_projectileSet;
	/// Gentle mode: a reaction shot of this turn, for the arrow at the soldier fired at (picture only).
	/// The arrow tells no more than the shot's trail did: it shows only once the bullet was drawn in view
	/// (seen), and the shooter's number turns only once it was drawn by the shooter (seenOrigin).
	struct GentleShot
	{
		const BattleUnit *shooter;
		Position from, at;
		int height;
		Uint32 ticks, id;
		bool seen, seenOrigin;
	};
	std::vector<GentleShot> _gentleShots;
	std::vector<const BattleUnit*> _gentleShooters;
	int _gentleTurn = -1;
	Uint32 _gentleShotId = 0, _gentleFlying = 0;
	/// Gentle mode: the bullet of the shot in flight was drawn at this voxel, this screen point.
	void noteGentleTrail(const Position &voxel, const Position &screen, int width);
	static const int GENTLE_ARROW_STEPS = 32;
	Surface *_gentleArrow[GENTLE_ARROW_STEPS] = {};
	int _gentleArrowScale = 0;
	/// Notes a reaction shot fired at the player's side (gentle mode).
	void noteGentleShot(const Projectile *projectile);
	/// Draws the arrows from the soldiers fired at towards their shooters (gentle mode).
	void drawGentleArrows(HdCanvas *surface);
	/// The arrow sprite pointing one of GENTLE_ARROW_STEPS ways, in world pixels.
	Surface *gentleArrow(int step);
	/// HD render: the area of the explosion the shot or throw being aimed would make (option oxceHdBlastArea):
	/// the power it would reach each tile with (by tile index, 0 = not reached), the strongest of them,
	/// and the colour of the damage type (0xRRGGBB). Recomputed only when what is aimed changes.
	std::vector<int> _blastPower;
	int _blastMax = 0;
	Uint32 _blastRgb = 0;
	Position _blastCenter = Position(-1, -1, -1);
	int _blastKeyPower = 0, _blastKeyRadius = 0;
	const void *_blastKeyType = nullptr;
	/// The aim hint of the building collapse (option oxceCollapse): the tiles marked "may fall" (by tile index),
	/// a part above the view level marked on the view level, and how many there are.
	std::vector<uint8_t> _blastFall;
	int _blastFallCount = 0;
	/// Works out the area for the current action and cursor (clears it when nothing explosive is aimed).
	void updateBlastArea(HdCanvas *surface);
	/// HD render: the kind of shot aimed, for its reticle style (oxceHdReticleArtillery / oxceHdReticleExplosive).
	enum AimKind { AIM_PLAIN, AIM_ARTILLERY, AIM_EXPLOSIVE };
	AimKind _aimKind = AIM_PLAIN;
	/// HD render: the arc of the aimed throw or arcing shot (option oxceHdAimArc), in voxels from the thrower; whether
	/// it reaches the target, and the colour of its dashes (0xRRGGBB). Worked out again only when the aim moves.
	std::vector<Position> _arcPath;
	bool _arcReaches = false;
	Uint32 _arcRgb = 0;
	const BattleUnit *_arcKeyActor = nullptr;
	const BattleItem *_arcKeyWeapon = nullptr;
	int _arcKeyType = 0, _arcKeyWeight = 0, _arcKeyTurn = 0;
	Position _arcKeyTarget, _arcKeyFrom;
	bool _arcKeyKneeled = false, _arcKeyCtrl = false;
	/// The dashes of the arc: ARC_DASH_ON voxels drawn of every ARC_DASH, running to the target one voxel an animation frame.
	static const int ARC_DASH = 10, ARC_DASH_ON = 6;
	/// Works out the aim kind, swaps its reticle style in and the arc for the current action and cursor.
	void updateAimHints(HdCanvas *surface);
	/// Draws the arc on top of the map.
	void drawAimArc(HdCanvas *surface);
	/// The parts of drawTerrain drawn after the tiles: the path preview, the arrow over the selected unit, the numbers of the units seen,
	/// the arrows of the motion scanner and of the deployment preview, the explosions, the muzzle flashes.
	void drawPathPreview(HdCanvas *surface, NumberText *_numWaypid, int beginX, int endX, int beginY, int endY, int beginZ, int endZ, bool turned);
	void drawSelectedArrow(HdCanvas *surface);
	void drawUnitMarkers(HdCanvas *surface);
	/// The badges and the labels the mods set over the units (BattleUnit::setDisplayBadge, setDisplayLabel).
	void drawUnitMarks(HdCanvas *surface);
	/// Is the number of drawUnitMarkers drawn over this unit?
	bool hasUnitMarker(const BattleUnit *unit) const;
	void drawScannerArrows(HdCanvas *surface);
	void drawDeployArrows(HdCanvas *surface);
	void drawExplosions(HdCanvas *surface);
	void drawMuzzleFlashes(HdCanvas *surface);
	/// What drawTerrain prepares before the tiles: the classic shot of this frame (oxceHdClassicShots), the open sea of the map and the sea beyond the edge.
	void hdFindClassicShot(HdClassicShot &classicShot, bool turned, bool hdFrames);
	void hdFindSea();
	void hdDrawSea(HdCanvas *surface, const Position &cameraPos, int itZ, bool front);
	/// The parts of drawTerrain's tile loop: the front cursor of the tile under the cursor.
	void drawCursorFront(HdCanvas *surface, Tile *tile, BattleUnit *unit, const Position &screenPosition, int itX, int itY, int itZ, bool explosiveReticle);
	/// The parts of drawTerrain's tile loop: the projectile on a tile.
	void drawProjectile(HdCanvas *surface, ItemSprite &itemSprite, const HdClassicShot &classicShot, bool turned, int viewX, int viewY, int itX, int itY, int itZ, int tileShade, int bulletLowX, int bulletLowY, int bulletHighX, int bulletHighY, int bulletSpan);
	/// The parts of drawTerrain's tile loop: the west and the north wall, the item on the floor, the smoke and the fire of a tile.
	void drawTileWalls(HdCanvas *surface, Tile *tile, const Position &mapPosition, const Position &screenPosition, bool turned, int obstacleShade, int addressObstacleEvery);
	void drawFloorItem(HdCanvas *surface, ItemSprite &itemSprite, Tile *tile, BattleItem *item, const Position &screenPosition, int tileShade, bool turned);
	void drawSmokeFire(HdCanvas *surface, Tile *tile, const Position &mapPosition, const Position &screenPosition, int itX, int itY, int itZ, int tileShade, bool cursorFadeOn);
	/// The parts of drawTerrain's tile loop: the floor of a tile, the marks on it, the back cursor.
	void drawTileFloor(HdCanvas *surface, Tile *tile, SurfaceRaw<const Uint8> tmpSurface, const Position &mapPosition, const Position &screenPosition, int tileShade, int obstacleShade, bool turned, bool hdFrames, int rot, bool hdWeather);
	void drawFloorMarks(HdCanvas *surface, Tile *tile, const Position &mapPosition, const Position &screenPosition, bool turned);
	void drawCursorBack(HdCanvas *surface, BattleUnit *unit, const Position &screenPosition, int itZ, bool explosiveReticle);
	/// HD render: "+N" under the reticle at canvas (x, y) - the power the shooter's stats add (option oxceHdAimSkillBonus).
	void drawSkillBonus(HdCanvas *surface, int x, int y);
	Text *_txtSkillBonus = nullptr;

	void drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position tileScreenPosition, bool topLayer, BattleUnit* movingUnit = nullptr);
	void drawTerrain(HdCanvas *canvas);
	void blitMessage(HdCanvas *target);
	void createCanvas();
	SDL_Color vaporTint(const Particle &p) const;
	SDL_Color vaporTintSoft(const Particle &p) const;
	/// The palette table of a vapor particle (the mod's table of its colour, or the plain grey smoke's own, XP-000301).
	const Uint8 *vaporLut(const Particle &p) const;
	/// The plain grey smoke (Particle::PlainSmokeColor): its four opacity levels, and the palette table built for the battle's palette.
	static const std::array<SDL_Color, 4> &plainSmokeTints(); // 4 = Mod::TransparenciesOpacityLevels
	bool buildPlainSmokeLut();
	std::vector<Uint8> _plainSmokeLut;
	/// HD light: the drawing shade of a tile, cached for the frame (reShade is not cheap in night vision).
	int hdShadeOf(Tile *tile);
	/// HD light: the color of the light on a tile from its light layers (ambient/fire/items/units).
	void hdTintOf(const Tile *tile, float *tint) const;
	/// HD light: computes the light field of a tile from its corners and hands it to the canvas.
	void updateHdLight(Tile *tile, int tileShade, const Position &pos);
	int getTerrainLevel(const Position& pos, int size) const;
	int getWallShade(TilePart part, Tile* tileFrot);
	/// HD lab: the mirrored and turned terrain frames of the turned map (made on first use, kept for the battle).
	HdTurn *_turn = nullptr;
	/// HD lab: the composite objects of the map, drawn whole in the turned view (found when it first turns).
	HdTurnGroups *_turnGroups = nullptr;
	/// HD lab: the wall on a back edge of a cell of the turned view - `left` the edge on the left of the screen
	/// (where the west wall stands unturned), else the right one (the north wall's). Returns the tile that owns
	/// it (nullptr off the map) and its part; its frame is mirrored when that part is the other one.
	Tile *turnedWall(const Position &pos, bool left, TilePart &part) const;
	/// HD lab: how an object stands in the turned view - drawn before the units of its cell (on its back
	/// edges) or after them, mirrored or not, and how far its frame moves on the screen (world pixels):
	/// an object on an edge of its tile goes to where that edge is now.
	struct TurnedObject { bool back; bool mirror; int dx, dy; };
	TurnedObject turnedObject(int bigWall) const;
	/// HD lab: a direction 0..7 as the turned view shows it (other values as they are).
	int turnedDir(int dir) const;
	/// HD interface (oxceHdPathStretch): a path preview's arrow, as many copies one behind another as the step is dear.
	void blitPathArrow(HdCanvas *canvas, SurfaceRaw<const Uint8> frame, int x, int y, int newBaseColor, const Tile *tile, const Position &mapPosition);
	int _iconHeight, _iconWidth, _messageColor;
	int _hostileBarColor, _neutralBarColor, _borderBarColor;
	const std::vector<Uint8> *_transparencies;
	bool _showObstacles;
	bool _showInfoOnCursor;
	// HD render test (deterministic frame capture), see Engine/HdTest.h
	bool _hdTestFrozen = false;
	std::string _hdTestMapDumpPath;
	CursorType _hdTestSavedCursorType = CT_NORMAL;
	int _hdTestSavedCursorSize = 1;
	double _lastDrawMs = 0.0;
public:
	/// Is the hidden movement screen on the canvas now (and not the terrain)? (Options::oxceHdEnemyTurn's strip)
	bool isHiddenScreenShown() const { return _messageOnCanvas; }
	/// Creates a new map at the specified position and size.
	Map(Game* game, int width, int height, int x, int y, int visibleMapHeight);
	/// Cleans up the map.
	~Map();
	/// Initializes the map.
	void init();
	/// Handles timers.
	void think() override;
	/// Draws the surface.
	void draw() override;
	void refreshAIProgress(int progress);
	/// Sets the palette.
	void setPalette(const SDL_Color *colors, int firstcolor = 0, int ncolors = 256) override;
	void refreshHiddenMovementBackground();
	/// Special handling for mouse press.
	void mousePress(Action *action, State *state) override;
	/// Special handling for mouse release.
	void mouseRelease(Action *action, State *state) override;
	/// Special handling for mouse over
	void mouseOver(Action *action, State *state) override;
	/// Special handling for key presses.
	void keyboardPress(Action *action, State *state) override;
	/// Special handling for key releases.
	void keyboardRelease(Action *action, State *state) override;
	/// Rotates the tile frames 0-7
	void animate(bool redraw);
	/// XP-000097: the tick of the picture's animation and nothing else (no ambient sounds, no door mechanics): for the
	/// time a menu is open over the battle; does nothing unless hdAnimWanted
	void animateDrawOnly();
	/// Options::oxceHdAnimHidden and an HD drawing mode (XP-000097): the picture's animation goes on where the classic game
	/// stops it - while a battle state is busy, in a menu over the battle, in an unseen enemy's turn
	bool hdAnimWanted() const;
	/// Sets the battlescape selector position relative to mouse position.
	void setSelectorPosition(int mx, int my);
	/// Gets the currently selected position.
	void getSelectorPosition(Position *pos) const;
	/// Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
	UnitWalkingOffset calculateWalkingOffset(const BattleUnit *unit) const;
	/// Screen offset of a unit hanging with no floor below: a sway in the air, a slow drift in the water.
	Position hoverBob(const BattleUnit *unit) const;
	/// Sets the 3D cursor type.
	void setCursorType(CursorType type, int size = 1);
	/// Gets the 3D cursor type.
	CursorType getCursorType() const;

	/// Sets projectile.
	void setProjectile(Projectile *projectile);
	/// Gets projectile.
	Projectile *getProjectile() const;
	/// Sets follow projectile flag.
	void setFollowProjectile(bool followProjectile) { _followProjectile = followProjectile; }
	/// Gets follow projectile flag.
	bool getFollowProjectile() const { return _followProjectile; }
	/// Gets alt pressed flag.
	bool isAltPressed() const { return _isAltPressed; }
	/// Gets ctrl pressed flag.
	bool isCtrlPressed() const { return _isCtrlPressed; }
	/// Add new vapor particle.
	void addVaporParticle(Position pos, Particle particle);
	/// Get all vapor for tile.
	Collections::Range<const Particle*> getVaporParticle(const Tile* tile, int topLayer) const;
	/// Gets explosion set.
	std::list<Explosion*> *getExplosions();
	/// Hands the explosion set over to the loose hits: they play on by themselves, frameMs a frame.
	void loosenExplosions(int frameMs);

	/// Shakes the drawn map for ms, by up to amp screen pixels fading out (Options::oxceHdCollapseShake; picture only).
	void shake(int amp, Uint32 ms);

	/// Gets the pointer to the camera.
	Camera *getCamera();
	/// Mouse-scrolls the camera.
	void scrollMouse();
	/// Keyboard-scrolls the camera.
	void scrollKey();
	/// fades in/out
	void fadeShade();
	/// Get waypoints vector.
	std::vector<Position> *getWaypoints();
	/// Clears all on-map markers of the visible unit indicators.
	void clearUnitMarkers();
	/// Sets an on-map marker for one visible unit indicator (0 clears the slot).
	void setUnitMarker(int index, const BattleUnit *unit, Uint8 color);
	/// Gentle mode: has this unit fired a reaction shot at the player's side in this turn?
	bool firedReactionThisTurn(const BattleUnit *unit) const;
	/// Set mouse-buttons' pressed state.
	void setButtonsPressed(Uint8 button, bool pressed);
	/// Sets the unitDying flag.
	void setUnitDying(bool flag);
	/// Refreshes the battlescape selector after scrolling.
	void refreshSelectorPosition();
	/// Blits the map: into the screen's world layer when the output is layered, else like any surface.
	void blit(SDL_Surface *surface) override;
	/// Special handling for updating map height.
	void setHeight(int height) override;
	/// Special handling for updating map width.
	void setWidth(int width) override;
	/// Get the vertical position of the hidden movement screen.
	int getMessageY() const;
	/// Get the icon height.
	int getIconHeight() const;
	/// Get the icon width.
	int getIconWidth() const;
	/// Convert a map position to a sound angle.
	int getSoundAngle(const Position& pos) const;
	/// Reset the camera smoothing bool.
	void resetCameraSmoothing();
	/// Set whether the screen should "flash" or not.
	void setBlastFlash(bool flash);
	/// Check if the screen is flashing this.
	bool getBlastFlash() const;
	/// Modify shade for fading
	int reShade(Tile *tile) const;
	int reShadeMinimap(int maxShade) const;
	/// HD render test: freeze all animation for one drawn frame and optionally dump the map surface.
	void hdTestFreeze(const std::string &mapDumpPath);
	/// The test bench's command `cloud`: a blood cloud on the selected unit (a hit cannot be aimed in a hidden run); false when there is none to put.
	bool hdTestBloodCloud();
	/// HD render test: true while the frozen frame has not been drawn yet.
	bool isHdTestFrozen() const { return _hdTestFrozen; }
	/// Is night vision currently on?
	bool isNightVisionOn() const { return _nightVisionOn; }
	/// Gets the debug vision mode (0 = off).
	int getDebugVisionMode() const { return _debugVisionMode; }
	/// Gets the current fade shade (night vision transition).
	int getFadeShade() const { return _fadeShade; }
	/// HD render scale factor read from BLANKS.PCK (1 = original 32x40 tiles).
	static int hdScale(Game *game);
	/// Steps of oxceHdFirePace and oxceHdSmokePace.
	static const int HD_ENVI_PACES = 5;
	/// Speed of the fire or smoke animation at a step of its pace option, percent of the stock one.
	static int hdEnviPercent(int pace);
	/// The animation clock of a burning or smoking tile in the HD modes, in timer ticks (picture only).
	static int hdEnviClock(int animFrame, Position pos, int pace);
	/// Gets the HD render scale k of this map.
	int getScale() const { return _k; }
	/// Changes the battle view zoom by `steps` (Ctrl + mouse wheel), keeping the place under the mouse where it
	/// is; false where the zoom is not available (the 8-bit display).
	bool zoomView(int steps);
	/// The battle view zoom, percent (100 = the map's own size).
	int getViewZoomPercent() const;
	/// The view's width and height, world pixels (the map's size divided by the zoom).
	int getViewWidth() const { return _viewWidth; }
	int getViewHeight() const { return _viewHeight; }
	/// The view's part above the icons, world pixels.
	int getViewVisibleHeight() const { return _visibleMapHeight; }
	/// Gets the name of the canvas type the map draws on (HD render test dumps).
	const char *getCanvasName() const;
	/// Selects how the canvas draws palette sprites (HdMode) and redraws the map.
	void setHdMode(int mode);
	/// Gets the mode the canvas draws palette sprites with.
	int getHdMode() const;
	/// Time the last full map draw took, milliseconds (HD render profiling).
	double getLastDrawMs() const { return _lastDrawMs; }
	/// Gets the tile sprite width the map geometry is based on (32 in vanilla).
	int getSpriteWidth() const { return _spriteWidth; }
	/// Gets the tile sprite height the map geometry is based on (40 in vanilla).
	int getSpriteHeight() const { return _spriteHeight; }
	/// toggle the night-vision mode
	void enableNightVision();
	void toggleNightVision();
	void toggleDebugVisionMode();
	void persistToggles();
	/// Resets obstacle markers.
	void resetObstacles();
	/// Enables obstacle markers.
	void enableObstacles();
	/// Disables obstacle markers.
	void disableObstacles();
};

}
