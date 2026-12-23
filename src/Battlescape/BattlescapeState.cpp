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
#include <algorithm>
#include <sstream>
#include <iomanip>
#include "AiProbe.h"
#include "../fmath.h"
#include <SDL_gfxPrimitives.h>
#include "Map.h"
#include "Camera.h"
#include "BattlescapeState.h"
#include "KillLog.h"
#include "AbortMissionState.h"
#include "TileEngine.h"
#include "ActionMenuState.h"
#include "SkillMenuState.h"
#include "UnitInfoState.h"
#include "InventoryState.h"
#include "AlienInventoryState.h"
#include "Pathfinding.h"
#include "BattlescapeGame.h"
#include "WarningMessage.h"
#include "InfoboxState.h"
#include "NoExperienceState.h"
#include "ExperienceOverviewState.h"
#include "TurnDiaryState.h"
#include "DebriefingState.h"
#include "MiniMapState.h"
#include "BattlescapeGenerator.h"
#include "BriefingState.h"
#include "ExtendedBattlescapeLinksState.h"
#include "../lodepng.h"
#include "../Geoscape/SelectMusicTrackState.h"
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Palette.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Screen.h"
#include "../Engine/Sound.h"
#include "../Engine/Action.h"
#include "../Engine/Script.h"
#include "../Engine/Logger.h"
#include "../Engine/Timer.h"
#include "../Engine/CrossPlatform.h"
#include "../Engine/HdTest.h"
#include "../Engine/HdCanvas.h"
#include "../Engine/HdWorkers.h"
#include "../Engine/HdUi.h"
#include "../Engine/HdUiArt.h"
#include "../Engine/HdBattleHud.h"
#include "../Engine/HdKillCam.h"
#include "../Engine/HdGentle.h"
#include "../version.h"
#include "../Interface/Cursor.h"
#include "../Interface/Text.h"
#include "../Interface/MusicNoteButton.h"
#include "../Interface/Bar.h"
#include "../Interface/BattlescapeButton.h"
#include "../Interface/NumberText.h"
#include "../Menu/CutsceneState.h"
#include "../Menu/LuaScreenState.h"
#include "../Menu/PauseState.h"
#include "../Menu/LoadGameState.h"
#include "../Menu/MainMenuState.h"
#include "../Engine/Exception.h"
#include "InfoboxOKState.h"
#include "../Menu/SaveGameState.h"
#include "../Mod/Mod.h"
#include "../Mod/LuaHost.h"
#include "../Mod/RuleItem.h"
#include "../Mod/AlienDeployment.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleUfo.h"
#include "../Savegame/Base.h"
#include "../Savegame/Craft.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/Soldier.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/HitLog.h"
#include "../Ufopaedia/Ufopaedia.h"
#include "../Savegame/Ufo.h"
#include "../Mod/RuleEnviroEffects.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/RuleInventory.h"
#include "../Mod/RuleSoldier.h"
#include "../Mod/RuleVideo.h"
#include "../Engine/HdItems.h"
#include "../Engine/HdLab.h"
#include "../Engine/HdPaletteShift.h"
#include "../Engine/HdSprites.h"
#include "../Mod/MapDataSet.h"
#include <algorithm>

namespace OpenXcom
{

namespace
{
	/// Refusals of a next stage in a row with no decision of the player in between, and the notice owed to the battle that comes back.
	int stageRefusals = 0;
	bool stageNotice = false;
	/// The game that came back from the record of its stage (BattlescapeGenerator::STAGE_KEEP): that record is its own.
	const SavedGame *stageKeepOwner = nullptr;

	/**
	 * HD render: carries the battle's palette transformation over to the HD frames (HdPaletteShift),
	 * once, when the HD frames are drawn at all and the palette of the battle's depth was swapped.
	 * @param transformed Whether the enviroEffects swapped any palette (and it was not reset since).
	 */
	void syncHdPaletteShift(Game *game, SavedBattleGame *save, bool transformed)
	{
		if (!transformed || Options::oxceHdMode == 0 || HdSprites::count() == 0 || HdPaletteShift::active())
		{
			return;
		}
		auto *enviro = save->getEnviroEffects();
		if (!enviro)
		{
			return;
		}
		const std::string name = save->getDepth() == 0 ? std::string("PAL_BATTLESCAPE") : "PAL_BATTLESCAPE_" + std::to_string(save->getDepth());
		if (enviro->getPaletteTransformations().count(name) == 0)
		{
			return;
		}
		Palette *shown = game->getMod()->getPalette(name, false);
		Palette *base = game->getMod()->getPalette("BACKUP_" + name, false);
		if (!shown || !base)
		{
			return;
		}
		std::vector<const SurfaceSet*> terrain;
		for (auto *data : *save->getMapDataSets())
		{
			if (data && data->getSurfaceset())
			{
				terrain.push_back(data->getSurfaceset());
			}
		}
		Log(LOG_INFO) << "HD palette shift: " << name << " of the battle, " << terrain.size() << " terrain set(s)";
		HdPaletteShift::install(shown->getColors(), base->getColors(), terrain);
	}
}

/**
 * Initializes all the elements in the Battlescape screen.
 * @param game Pointer to the core game.
 */
BattlescapeState::BattlescapeState() :
	_reserve(0), _touchButtonsEnabled(false), _manaBarVisible(false),
	_firstInit(true), _paletteResetNeeded(false), _paletteResetRequested(false),
	_isMouseScrolling(false), _isMouseScrolled(false),
	_xBeforeMouseScrolling(0), _yBeforeMouseScrolling(0),
	_totalMouseMoveX(0), _totalMouseMoveY(0), _mouseMovedOverThreshold(0), _mouseOverIcons(false),
	_autosave(0),
	_numberOfDirectlyVisibleUnits(0), _numberOfEnemiesTotal(0), _numberOfEnemiesTotalPlusWounded(0)
{
	setHdScreen("battleMap");   // the map and the panel are not under a screen's theme (the geoscape lies below them in the stack): XP-000479's options
	_save = _game->getSavedGame()->getSavedBattle();

	std::fill_n(_visibleUnit, 10, (BattleUnit*)(0));

	const int screenWidth = Options::baseXResolution;
	const int screenHeight = Options::baseYResolution;
	const int iconsWidth = _game->getMod()->getInterface("battlescape")->getElement("icons")->w;
	const int iconsHeight = _game->getMod()->getInterface("battlescape")->getElement("icons")->h;
	const int visibleMapHeight = screenHeight - iconsHeight;
	const int x = screenWidth/2 - iconsWidth/2;
	const int y = screenHeight - iconsHeight;

	_indicatorTextColor = _game->getMod()->getInterface("battlescape")->getElement("visibleUnits")->color;
	_indicatorGreen = _game->getMod()->getInterface("battlescape")->getElement("squadsightUnits")->color;
	_indicatorBlue = _game->getMod()->getInterface("battlescape")->getElement("woundedUnits")->color;
	_indicatorPurple = _game->getMod()->getInterface("battlescape")->getElement("passingOutUnits")->color;

	_twoHandedRed = _game->getMod()->getInterface("battlescape")->getElement("twoHandedRed")->color;
	_twoHandedGreen = _game->getMod()->getInterface("battlescape")->getElement("twoHandedGreen")->color;

	_tooltipDefaultColor = _game->getMod()->getInterface("battlescape")->getElement("textTooltip")->color;

	_medikitRed = _game->getMod()->getInterface("battlescape")->getElement("medikitRed")->color;
	_medikitGreen = _game->getMod()->getInterface("battlescape")->getElement("medikitGreen")->color;
	_medikitBlue = _game->getMod()->getInterface("battlescape")->getElement("medikitBlue")->color;
	_medikitOrange = _game->getMod()->getInterface("battlescape")->getElement("medikitOrange")->color;

	// Create buttonbar - this should be on the centerbottom of the screen
	_icons = new HdHudPanel(iconsWidth, iconsHeight, x, y);
	// its arrow: at the top right, short of the visible units' buttons (visibleUnits at x 300 hang above the panel)
	_btnPanelHide = new HdPanelToggle(14, 7, x + iconsWidth - 38, y - 7);

	// Create the battlemap view
	// the actual map height is the total height minus the height of the buttonbar
	// HD render: the world layer must be k times the base resolution before the map draws into it
	_game->getScreen()->setWorldScale(Map::hdScale(_game));
	// HD render: drawing k times more pixels can take longer than the unit speed settings ask per step;
	// let the game timer catch up a few steps per frame so that the settings still mean what they say
	Timer::hdFrameSkip = Map::hdScale(_game) > 1 ? std::max(0, Options::oxceHdFrameSkip) : 0;
	if (Map::hdScale(_game) > 1 && !_game->getScreen()->isLayered())
	{
		Log(LOG_WARNING) << "HD render: sprite scale " << Map::hdScale(_game) << "x needs a 32-bit display (OpenGL or an xBRZ/HQx filter); the battlescape will be drawn cropped";
	}
	_map = new Map(_game, screenWidth, screenHeight, 0, 0, visibleMapHeight);

	_numLayers = new NumberText(3, 5, x + 232, y + 6);
	_rank = new Surface(26, 23, x + 107, y + 33);

	// Create buttons
	_btnUnitUp = new BattlescapeButton(32, 16, x + 48, y);
	_btnUnitDown = new BattlescapeButton(32, 16, x + 48, y + 16);
	_btnMapUp = new BattlescapeButton(32, 16, x + 80, y);
	_btnMapDown = new BattlescapeButton(32, 16, x + 80, y + 16);
	_btnShowMap = new BattlescapeButton(32, 16, x + 112, y);
	_btnKneel = new BattlescapeButton(32, 16, x + 112, y + 16);
	_btnInventory = new BattlescapeButton(32, 16, x + 144, y);
	_btnCenter = new BattlescapeButton(32, 16, x + 144, y + 16);
	_btnNextSoldier = new BattlescapeButton(32, 16, x + 176, y);
	_btnNextStop = new BattlescapeButton(32, 16, x + 176, y + 16);
	_btnShowLayers = new BattlescapeButton(32, 16, x + 208, y);
	_btnHelp = new BattlescapeButton(32, 16, x + 208, y + 16);
	_btnEndTurn = new BattlescapeButton(32, 16, x + 240, y);
	_btnAbort = new BattlescapeButton(32, 16, x + 240, y + 16);
	_btnStats = new InteractiveSurface(164, 23, x + 107, y + 33);
	_btnReserveNone = new BattlescapeButton(17, 11, x + 60, y + 33);
	_btnReserveSnap = new BattlescapeButton(17, 11, x + 78, y + 33);
	_btnReserveAimed = new BattlescapeButton(17, 11, x + 60, y + 45);
	_btnReserveAuto = new BattlescapeButton(17, 11, x + 78, y + 45);
	_btnReserveKneel = new BattlescapeButton(10, 23, x + 96, y + 33);
	_btnZeroTUs = new BattlescapeButton(10, 23, x + 49, y + 33);
	_btnLeftHandItem = new InteractiveSurface(32, 48, x + 8, y + 4);
	_btnRightHandItem = new InteractiveSurface(32, 48, x + 280, y + 4);
	_numAmmoLeft.reserve(RuleItem::AmmoSlotMax);
	_numAmmoRight.reserve(RuleItem::AmmoSlotMax);
	for (int slot = 0; slot < RuleItem::AmmoSlotMax; ++slot)
	{
		_numAmmoLeft.push_back(new NumberText(30, 5, x + 8, y + 4 + 6 * slot));
		_numAmmoRight.push_back(new NumberText(30, 5, x + 280, y + 4 + 6 * slot));
	}
	_numMedikitLeft.reserve(RuleItem::MedikitSlots);
	_numMedikitRight.reserve(RuleItem::MedikitSlots);
	for (int slot = 0; slot < RuleItem::MedikitSlots; ++slot)
	{
		_numMedikitLeft.push_back(new NumberText(30, 5, x + 9, y + 32 + 7 * slot));
		_numMedikitRight.push_back(new NumberText(30, 5, x + 281, y + 32 + 7 * slot));
	}
	_numTwoHandedIndicatorLeft = new NumberText(10, 5, x + 36, y + 46);
	_numTwoHandedIndicatorRight = new NumberText(10, 5, x + 308, y + 46);
	const int visibleUnitX = _game->getMod()->getInterface("battlescape")->getElement("visibleUnits")->x;
	const int visibleUnitY = _game->getMod()->getInterface("battlescape")->getElement("visibleUnits")->y;
	for (int i = 0; i < VISIBLE_MAX; ++i)
	{
		_btnVisibleUnit[i] = new InteractiveSurface(15, 12, x + visibleUnitX, y + visibleUnitY - (i * 13));
		_numVisibleUnit[i] = new NumberText(15, 12, _btnVisibleUnit[i]->getX() + 6 , _btnVisibleUnit[i]->getY() + 4);
	}
	_numVisibleUnit[9]->setX(_numVisibleUnit[9]->getX() - 2); // center number 10
	// HD interface: the TrueType digit in the middle of its marker, not at the classic digit's corner
	for (int i = 0; i < VISIBLE_MAX; ++i)
	{
		_numVisibleUnit[i]->setHdBox(_btnVisibleUnit[i]->getX() - _numVisibleUnit[i]->getX(), _btnVisibleUnit[i]->getY() - _numVisibleUnit[i]->getY(), 15, 12);
		_numVisibleUnit[i]->setHdPlate(_btnVisibleUnit[i]);
	}
	_warning = new WarningMessage(224, 24, x + 48, y + 32);
	_btnLaunch = new BattlescapeButton(32, 24, screenWidth - 32, 0); // we need screenWidth, because that is independent of the black bars on the screen
	_btnLaunch->setVisible(false);
	_btnPsi = new BattlescapeButton(32, 24, screenWidth - 32, 25); // we need screenWidth, because that is independent of the black bars on the screen
	_btnPsi->setVisible(false);
	_btnSpecial = new BattlescapeButton(32, 24, screenWidth - 32, 25); // we need screenWidth, because that is independent of the black bars on the screen
	_btnSpecial->setVisible(false);
	_btnSkills = new BattlescapeButton(32, 24, screenWidth - 32, 25); // we need screenWidth, because that is independent of the black bars on the screen
	_btnSkills->setVisible(false);

	{
		int posX = (screenWidth - 32);
		for (auto& pos :  _posSpecialActions)
		{
			pos = posX;
			posX -= 32;
		}
	}


	// Reset touch flags
	_game->resetTouchButtonFlags();

	_btnCtrl = new BattlescapeButton(32, 24, 2, 10);
	_btnAlt = new BattlescapeButton(32, 24, 2, 35);
	_btnShift = new BattlescapeButton(32, 24, 2, 60);
	_btnRMB = new BattlescapeButton(32, 24, 2, 85);
	_btnMMB = new BattlescapeButton(32, 24, 2, 110);

	// Create soldier stats summary
	_rankTiny = new Surface(7, 7, x + 135, y + 33);
	_txtName = new Text(136, 10, x + 135, y + 32);

	_manaBarVisible = _game->getMod()->isManaFeatureEnabled()
		&& _game->getMod()->isManaBarEnabled()
		&& _game->getSavedGame()->isManaUnlocked(_game->getMod());
	int step = _manaBarVisible ? 3 : 4;

	_numTimeUnits = new NumberText(15, 5, x + 136, y + 42);
	_barTimeUnits = new Bar(102, 3, x + 170, y + 41);

	_numEnergy = new NumberText(15, 5, x + 154, y + 42);
	_barEnergy = new Bar(102, 3, x + 170, y + 41 + step);

	_numHealth = new NumberText(15, 5, x + 136, y + 50);
	_barHealth= new Bar(102, 3, x + 170, y + 41 + step*2);

	_numMorale = new NumberText(15, 5, x + 154, y + 50);
	_barMorale = new Bar(102, 3, x + 170, y + 41 + step*3);

	if (_manaBarVisible)
	{
		_barMana = new Bar(102, 3, x + 170, y + 41 + step*4);
	}

	_txtDebug = new Text(300, 10, 20, 0);
	_txtTooltip = new Text(300, 10, x + 2, y - 10);

	// Palette transformations
	auto* enviro = _save->getEnviroEffects();
	applyPaletteTransformations();

	// Set palette
	_save->setPaletteByDepth(this);
	syncHdPaletteShift(_game, _save, _paletteResetNeeded);

	if (_game->getMod()->getInterface("battlescape")->getElementOptional("pathfinding"))
	{
		const Element *pathing = _game->getMod()->getInterface("battlescape")->getElement("pathfinding");

		Pathfinding::green = pathing->color;
		Pathfinding::yellow = pathing->color2;
		Pathfinding::red = pathing->border;
	}

	add(_map);
	add(_icons);

	// Add in custom reserve buttons
	Surface *icons = _game->getMod()->getSurface("ICONS.PCK");
	if (_game->getMod()->getSurface("TFTDReserve", false))
	{
		Surface *tftdIcons = _game->getMod()->getSurface("TFTDReserve");
		tftdIcons->blitNShade(icons, 48, 176);
	}

	// there is some cropping going on here, because the icons image is 320x200 while we only need the bottom of it.
	SurfaceCrop crop = icons->getCrop();
	crop.getCrop()->x = 0;
	crop.getCrop()->y = 200 - iconsHeight;
	crop.getCrop()->w = iconsWidth;
	crop.getCrop()->h = iconsHeight;
	// we need to blit the icons before we add the battlescape buttons, as they copy the underlying parent surface.
	crop.blit(_icons);

	// this is a hack to fix the single transparent pixel on TFTD's icon panel.
	if (_game->getMod()->getInterface("battlescape")->getElement("icons")->TFTDMode)
	{
		_icons->setPixel(46, 44, 8);
	}

	// custom OXCE links button
	if (Options::oxceLinks && _game->getMod()->getSurface("oxceLinks", false))
	{
		Surface* oxceLinks = _game->getMod()->getSurface("oxceLinks");
		oxceLinks->blitNShade(_icons, 208, 0);

		_numLayers->setVisible(false);
	}

	add(_rank, "rank", "battlescape", _icons);
	add(_rankTiny, "rank", "battlescape", _icons);
	add(_btnUnitUp, "buttonUnitUp", "battlescape", _icons);
	add(_btnUnitDown, "buttonUnitDown", "battlescape", _icons);
	add(_btnMapUp, "buttonMapUp", "battlescape", _icons);
	add(_btnMapDown, "buttonMapDown", "battlescape", _icons);
	add(_btnShowMap, "buttonShowMap", "battlescape", _icons);
	add(_btnKneel, "buttonKneel", "battlescape", _icons);
	add(_btnInventory, "buttonInventory", "battlescape", _icons);
	add(_btnCenter, "buttonCenter", "battlescape", _icons);
	add(_btnNextSoldier, "buttonNextSoldier", "battlescape", _icons);
	add(_btnNextStop, "buttonNextStop", "battlescape", _icons);
	add(_btnShowLayers, "buttonShowLayers", "battlescape", _icons);
	add(_numLayers, "numLayers", "battlescape", _icons);
	add(_btnHelp, "buttonHelp", "battlescape", _icons);
	add(_btnEndTurn, "buttonEndTurn", "battlescape", _icons);
	add(_btnAbort, "buttonAbort", "battlescape", _icons);
	add(_btnStats, "buttonStats", "battlescape", _icons);
	// XP-000575: the note that opens the music player, in the gap between the soldier's stats and the right hand's item
	_btnMusic = new MusicNoteButton(_game, x + 271, y + 34);
	add(_btnMusic);
	_btnMusic->onMouseClick((ActionHandler)&BattlescapeState::btnSelectMusicTrackClick);
	add(_txtName, "textName", "battlescape", _icons);
	// need to do this here, because of TFTD
	if (_game->getMod()->getSurface("AvatarBackground", false))
	{
		// put tiny rank icon where name used to be
		_rankTiny->setX(_txtName->getX());
		_rankTiny->setY(_txtName->getY() + 1);
		// move name more to the right
		_txtName->setWidth(_txtName->getWidth() - 8);
		_txtName->setX(_txtName->getX() + 8);
	}
	add(_numTimeUnits, "numTUs", "battlescape", _icons);
	add(_numEnergy, "numEnergy", "battlescape", _icons);
	add(_numHealth, "numHealth", "battlescape", _icons);
	add(_numMorale, "numMorale", "battlescape", _icons);
	add(_barTimeUnits, "barTUs", "battlescape", _icons);
	add(_barEnergy, "barEnergy", "battlescape", _icons);
	add(_barHealth, "barHealth", "battlescape", _icons);
	add(_barMorale, "barMorale", "battlescape", _icons);
	if (_manaBarVisible)
	{
		add(_barMana, "barMana", "battlescape", _icons);
	}
	add(_btnReserveNone, "buttonReserveNone", "battlescape", _icons);
	add(_btnReserveSnap, "buttonReserveSnap", "battlescape", _icons);
	add(_btnReserveAimed, "buttonReserveAimed", "battlescape", _icons);
	add(_btnReserveAuto, "buttonReserveAuto", "battlescape", _icons);
	add(_btnReserveKneel, "buttonReserveKneel", "battlescape", _icons);
	add(_btnZeroTUs, "buttonZeroTUs", "battlescape", _icons);
	add(_btnLeftHandItem, "buttonLeftHand", "battlescape", _icons);
	add(_btnRightHandItem, "buttonRightHand", "battlescape", _icons);
	for (int slot = 0; slot < RuleItem::AmmoSlotMax; ++slot)
	{
		add(_numAmmoLeft[slot], "numAmmoLeft", "battlescape", _icons);
		add(_numAmmoRight[slot], "numAmmoRight", "battlescape", _icons);
	}
	for (int slot = 0; slot < RuleItem::MedikitSlots; ++slot)
	{
		add(_numMedikitLeft[slot], "numMedikitLeft", "battlescape", _icons);
		add(_numMedikitRight[slot], "numMedikitRight", "battlescape", _icons);
	}
	add(_numTwoHandedIndicatorLeft, "numTwoHandedIndicatorLeft", "battlescape", _icons);
	add(_numTwoHandedIndicatorRight, "numTwoHandedIndicatorRight", "battlescape", _icons);
	for (int i = 0; i < VISIBLE_MAX; ++i)
	{
		add(_btnVisibleUnit[i]);
		add(_numVisibleUnit[i]);
	}
	add(_warning, "warning", "battlescape", _icons);
	add(_btnPanelHide);
	_btnPanelHide->setVisible(false); // think() shows it when the panel is the modern one
	_hdTurnMark = new HdTurnMark(screenWidth, screenHeight);
	add(_hdTurnMark);
	_hdTurnMark->setVisible(false); // think() shows it in the enemy's and the neutrals' turn (oxceHdEnemyTurn)
	add(_txtDebug);
	add(_txtTooltip, "textTooltip", "battlescape", _icons);

	// HD interface, modern skin: what the panel draws under the widgets (where the ruleset put them),
	// and the pictogram of each button
	{
		HdHudPanel *panel = static_cast<HdHudPanel*>(_icons);
		panel->addPart(HdHudPanel::PART_HAND, _btnLeftHandItem);
		panel->addPart(HdHudPanel::PART_HAND, _btnRightHandItem);
		for (auto *numbers : { &_numAmmoLeft, &_numAmmoRight, &_numMedikitLeft, &_numMedikitRight })
		{
			for (NumberText *number : *numbers)
			{
				panel->addPart(HdHudPanel::PART_COUNT, number);
			}
		}
		panel->addPart(HdHudPanel::PART_COUNT, _numTwoHandedIndicatorLeft);
		panel->addPart(HdHudPanel::PART_COUNT, _numTwoHandedIndicatorRight);
		panel->addPart(HdHudPanel::PART_CARD, _btnStats);
		panel->addPart(HdHudPanel::PART_RANK, _rank);
		for (NumberText *number : { _numTimeUnits, _numEnergy, _numHealth, _numMorale })
		{
			panel->addPart(HdHudPanel::PART_CHIP, number, number->getColor());
		}
		for (Bar *bar : { _barTimeUnits, _barEnergy, _barHealth, _barMorale })
		{
			panel->addPart(HdHudPanel::PART_BAR, bar);
		}
		if (_manaBarVisible)
		{
			panel->addPart(HdHudPanel::PART_BAR, _barMana);
		}
		const bool links = Options::oxceLinks && _game->getMod()->getSurface("oxceLinks", false);
		const std::pair<BattlescapeButton*, HdBattleHud::Icon> pictograms[] = {
			{ _btnUnitUp, HdBattleHud::ICON_UNIT_UP }, { _btnUnitDown, HdBattleHud::ICON_UNIT_DOWN },
			{ _btnMapUp, HdBattleHud::ICON_MAP_UP }, { _btnMapDown, HdBattleHud::ICON_MAP_DOWN },
			{ _btnShowMap, HdBattleHud::ICON_SHOW_MAP }, { _btnKneel, HdBattleHud::ICON_KNEEL },
			{ _btnInventory, HdBattleHud::ICON_INVENTORY }, { _btnCenter, HdBattleHud::ICON_CENTER },
			{ _btnNextSoldier, HdBattleHud::ICON_NEXT_SOLDIER }, { _btnNextStop, HdBattleHud::ICON_NEXT_STOP },
			{ _btnShowLayers, links ? HdBattleHud::ICON_LINKS : HdBattleHud::ICON_SHOW_LAYERS }, { _btnHelp, HdBattleHud::ICON_OPTIONS },
			{ _btnEndTurn, HdBattleHud::ICON_END_TURN }, { _btnAbort, HdBattleHud::ICON_ABORT },
			{ _btnReserveNone, HdBattleHud::ICON_RESERVE_NONE }, { _btnReserveSnap, HdBattleHud::ICON_RESERVE_SNAP },
			{ _btnReserveAimed, HdBattleHud::ICON_RESERVE_AIMED }, { _btnReserveAuto, HdBattleHud::ICON_RESERVE_AUTO },
			{ _btnReserveKneel, HdBattleHud::ICON_RESERVE_KNEEL }, { _btnZeroTUs, HdBattleHud::ICON_ZERO_TUS },
		};
		for (const auto &icon : pictograms)
		{
			icon.first->setHdIcon(icon.second);
		}
	}
	add(_btnLaunch);
	_game->getMod()->getSurfaceSet("SPICONS.DAT")->getFrame(0)->blitNShade(_btnLaunch, 0, 0);
	add(_btnPsi);
	_game->getMod()->getSurfaceSet("SPICONS.DAT")->getFrame(1)->blitNShade(_btnPsi, 0, 0);
	add(_btnSpecial);
	_game->getMod()->getSurfaceSet("SPICONS.DAT")->getFrame(1)->blitNShade(_btnSpecial, 0, 0); // use psi button for default
	add(_btnSkills);
	_game->getMod()->getSurfaceSet("SPICONS.DAT")->getFrame(1)->blitNShade(_btnSkills, 0, 0); // use psi button for default

	add(_btnCtrl);
	add(_btnAlt);
	add(_btnShift);
	add(_btnRMB);
	add(_btnMMB);

	_game->getMod()->getSurfaceSet("Touch")->getFrame(0)->blitNShade(_btnCtrl, 0, 0);
	_game->getMod()->getSurfaceSet("Touch")->getFrame(2)->blitNShade(_btnAlt, 0, 0);
	_game->getMod()->getSurfaceSet("Touch")->getFrame(4)->blitNShade(_btnShift, 0, 0);
	_game->getMod()->getSurfaceSet("Touch")->getFrame(6)->blitNShade(_btnRMB, 0, 0);
	_game->getMod()->getSurfaceSet("Touch")->getFrame(8)->blitNShade(_btnMMB, 0, 0);

	_btnCtrl->initSurfaces(_game->getMod()->getSurfaceSet("Touch")->getFrame(1));
	_btnAlt->initSurfaces(_game->getMod()->getSurfaceSet("Touch")->getFrame(3));
	_btnShift->initSurfaces(_game->getMod()->getSurfaceSet("Touch")->getFrame(5));
	_btnRMB->initSurfaces(_game->getMod()->getSurfaceSet("Touch")->getFrame(7));
	_btnMMB->initSurfaces(_game->getMod()->getSurfaceSet("Touch")->getFrame(9));

	// Set up objects
	_map->init();
	_map->onMouseOver((ActionHandler)&BattlescapeState::mapOver);
	_map->onMousePress((ActionHandler)&BattlescapeState::mapPress);
	_map->onMouseClick((ActionHandler)&BattlescapeState::mapClick, 0);
	_map->onMouseIn((ActionHandler)&BattlescapeState::mapIn);

	_numLayers->setColor(Palette::blockOffset(1)-2);
	_numLayers->setValue(1);

	for (int slot = 0; slot < RuleItem::AmmoSlotMax; ++slot)
	{
		_numAmmoLeft[slot]->setValue(999);
		_numAmmoRight[slot]->setValue(999);
	}
	for (int slot = 0; slot < RuleItem::MedikitSlots; ++slot)
	{
		_numMedikitLeft[slot]->setValue(999);
		_numMedikitRight[slot]->setValue(999);
	}
	_numTwoHandedIndicatorLeft->setValue(2);
	_numTwoHandedIndicatorRight->setValue(2);

	_icons->onMouseIn((ActionHandler)&BattlescapeState::mouseInIcons);
	_icons->onMouseOut((ActionHandler)&BattlescapeState::mouseOutIcons);
	_btnPanelHide->onMouseClick((ActionHandler)&BattlescapeState::btnPanelHideClick);
	// the key does what the arrow does, so it works while the arrow is there (an invisible surface takes no keys)
	_btnPanelHide->onKeyboardPress((ActionHandler)&BattlescapeState::btnPanelHideClick, Options::keyBattlePanelHide);
	// a click on the arrow is not one on the map under it
	_btnPanelHide->onMouseIn((ActionHandler)&BattlescapeState::mouseInPanelArrow);
	_btnPanelHide->onMouseOut((ActionHandler)&BattlescapeState::mouseOutPanelArrow);

	_btnUnitUp->onMouseClick((ActionHandler)&BattlescapeState::btnUnitUpClick);
	_btnUnitUp->onKeyboardPress((ActionHandler)&BattlescapeState::btnUnitUpClick, Options::keyBattleUnitUp);
	_btnUnitUp->setTooltip("STR_UNIT_LEVEL_ABOVE");
	_btnUnitUp->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnUnitUp->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnUnitDown->onMouseClick((ActionHandler)&BattlescapeState::btnUnitDownClick);
	_btnUnitDown->onKeyboardPress((ActionHandler)&BattlescapeState::btnUnitDownClick, Options::keyBattleUnitDown);
	_btnUnitDown->setTooltip("STR_UNIT_LEVEL_BELOW");
	_btnUnitDown->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnUnitDown->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnMapUp->onMouseClick((ActionHandler)&BattlescapeState::btnMapUpClick);
	_btnMapUp->onKeyboardPress((ActionHandler)&BattlescapeState::btnMapUpClick, Options::keyBattleLevelUp);
	_btnMapUp->setTooltip("STR_VIEW_LEVEL_ABOVE");
	_btnMapUp->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnMapUp->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnMapDown->onMouseClick((ActionHandler)&BattlescapeState::btnMapDownClick);
	_btnMapDown->onKeyboardPress((ActionHandler)&BattlescapeState::btnMapDownClick, Options::keyBattleLevelDown);
	_btnMapDown->setTooltip("STR_VIEW_LEVEL_BELOW");
	_btnMapDown->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnMapDown->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnShowMap->onMouseClick((ActionHandler)&BattlescapeState::btnShowMapClick);
	_btnShowMap->onKeyboardPress((ActionHandler)&BattlescapeState::btnShowMapClick, Options::keyBattleMap);
	_btnShowMap->setTooltip("STR_MINIMAP");
	_btnShowMap->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnShowMap->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnKneel->onMouseClick((ActionHandler)&BattlescapeState::btnKneelClick);
	_btnKneel->onKeyboardPress((ActionHandler)&BattlescapeState::btnKneelClick, Options::keyBattleKneel);
	_btnKneel->setTooltip("STR_KNEEL");
	_btnKneel->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnKneel->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);
	_btnKneel->allowToggleInversion();

	_btnInventory->onMouseClick((ActionHandler)&BattlescapeState::btnInventoryClick);
	_btnInventory->onKeyboardPress((ActionHandler)&BattlescapeState::btnInventoryClick, Options::keyBattleInventory);
	_btnInventory->setTooltip("STR_INVENTORY");
	_btnInventory->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnInventory->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnCenter->onMouseClick((ActionHandler)&BattlescapeState::btnCenterClick);
	_btnCenter->onKeyboardPress((ActionHandler)&BattlescapeState::btnCenterClick, Options::keyBattleCenterUnit);
	_btnCenter->setTooltip("STR_CENTER_SELECTED_UNIT");
	_btnCenter->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnCenter->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnNextSoldier->onMouseClick((ActionHandler)&BattlescapeState::btnNextSoldierClick, SDL_BUTTON_LEFT);
	_btnNextSoldier->onMouseClick((ActionHandler)&BattlescapeState::btnPrevSoldierClick, SDL_BUTTON_RIGHT);
	_btnNextSoldier->onKeyboardPress((ActionHandler)&BattlescapeState::btnNextSoldierClick, Options::keyBattleNextUnit);
	_btnNextSoldier->onKeyboardPress((ActionHandler)&BattlescapeState::btnPrevSoldierClick, Options::keyBattlePrevUnit);
	_btnNextSoldier->setTooltip("STR_NEXT_UNIT");
	_btnNextSoldier->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnNextSoldier->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	if (Options::oxceSwapDontReselectActions)
	{
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopMClick, SDL_BUTTON_LEFT);
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopRClick, SDL_BUTTON_RIGHT);
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopLClick, SDL_BUTTON_MIDDLE);
		_btnNextStop->onKeyboardPress((ActionHandler)&BattlescapeState::btnNextStopMClick, Options::keyBattleDeselectUnit);
	}
	else
	{
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopLClick, SDL_BUTTON_LEFT);
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopRClick, SDL_BUTTON_RIGHT);
		_btnNextStop->onMouseClick((ActionHandler)&BattlescapeState::btnNextStopMClick, SDL_BUTTON_MIDDLE);
		_btnNextStop->onKeyboardPress((ActionHandler)&BattlescapeState::btnNextStopLClick, Options::keyBattleDeselectUnit);
	}
	_btnNextStop->setTooltip("STR_DESELECT_UNIT");
	_btnNextStop->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnNextStop->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnShowLayers->onMouseClick((ActionHandler)&BattlescapeState::btnShowLayersClick);
	_btnShowLayers->setTooltip(Options::oxceLinks ? "STR_EXTENDED_LINKS" : "STR_MULTI_LEVEL_VIEW");
	_btnShowLayers->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnShowLayers->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);
	_btnShowLayers->onKeyboardPress((ActionHandler)&BattlescapeState::btnShowLayersClickOrig, Options::keyBattleShowLayers);
	_btnShowLayers->onKeyboardPress((ActionHandler)&BattlescapeState::btnUfopaediaClick, Options::keyGeoUfopedia);

	_btnHelp->onMouseClick((ActionHandler)&BattlescapeState::btnHelpClick);
	if (!_save->isPreview())
	{
		_btnHelp->onKeyboardPress((ActionHandler)&BattlescapeState::btnHelpClick, Options::keyBattleOptions);
	}
	_btnHelp->setTooltip("STR_OPTIONS");
	_btnHelp->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnHelp->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnEndTurn->onMouseClick((ActionHandler)&BattlescapeState::btnEndTurnClick);
	_btnEndTurn->onKeyboardPress((ActionHandler)&BattlescapeState::btnEndTurnClick, Options::keyBattleEndTurn);
	if (_save->isPreview())
	{
		_btnEndTurn->onKeyboardPress((ActionHandler)&BattlescapeState::btnEndTurnClick, Options::keyBattleOptions); // Esc
	}
	_btnEndTurn->setTooltip("STR_END_TURN");
	_btnEndTurn->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipInEndTurn);
	_btnEndTurn->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnAbort->onMouseClick((ActionHandler)&BattlescapeState::btnAbortClick);
	_btnAbort->onKeyboardPress((ActionHandler)&BattlescapeState::btnAbortClick, Options::keyBattleAbort);
	_btnAbort->setTooltip("STR_ABORT_MISSION");
	_btnAbort->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnAbort->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnStats->onMouseClick((ActionHandler)&BattlescapeState::btnStatsClick);
	_btnStats->onMouseClick((ActionHandler)&BattlescapeState::btnStatsClick, SDL_BUTTON_RIGHT);
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnStatsClick, Options::keyBattleStats);
	_btnStats->setTooltip("STR_UNIT_STATS");
	_btnStats->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnStats->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnLeftHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnLeftHandItemClick);
	_btnLeftHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnLeftHandItemClick, SDL_BUTTON_RIGHT);
	_btnLeftHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnLeftHandItemClick, SDL_BUTTON_MIDDLE);
	_btnLeftHandItem->onKeyboardPress((ActionHandler)&BattlescapeState::btnLeftHandItemClick, Options::keyBattleUseLeftHand);
	_btnLeftHandItem->setTooltip("STR_USE_LEFT_HAND");
	_btnLeftHandItem->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipInExtraLeftHand);
	_btnLeftHandItem->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnRightHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnRightHandItemClick);
	_btnRightHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnRightHandItemClick, SDL_BUTTON_RIGHT);
	_btnRightHandItem->onMouseClick((ActionHandler)&BattlescapeState::btnRightHandItemClick, SDL_BUTTON_MIDDLE);
	_btnRightHandItem->onKeyboardPress((ActionHandler)&BattlescapeState::btnRightHandItemClick, Options::keyBattleUseRightHand);
	_btnRightHandItem->setTooltip("STR_USE_RIGHT_HAND");
	_btnRightHandItem->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipInExtraRightHand);
	_btnRightHandItem->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnReserveNone->onMouseClick((ActionHandler)&BattlescapeState::btnReserveClick);
	_btnReserveNone->onKeyboardPress((ActionHandler)&BattlescapeState::btnReserveClick, Options::keyBattleReserveNone);
	_btnReserveNone->setTooltip("STR_DONT_RESERVE_TIME_UNITS");
	_btnReserveNone->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnReserveNone->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnReserveSnap->onMouseClick((ActionHandler)&BattlescapeState::btnReserveClick);
	_btnReserveSnap->onKeyboardPress((ActionHandler)&BattlescapeState::btnReserveClick, Options::keyBattleReserveSnap);
	_btnReserveSnap->setTooltip("STR_RESERVE_TIME_UNITS_FOR_SNAP_SHOT");
	_btnReserveSnap->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnReserveSnap->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnReserveAimed->onMouseClick((ActionHandler)&BattlescapeState::btnReserveClick);
	_btnReserveAimed->onKeyboardPress((ActionHandler)&BattlescapeState::btnReserveClick, Options::keyBattleReserveAimed);
	_btnReserveAimed->setTooltip("STR_RESERVE_TIME_UNITS_FOR_AIMED_SHOT");
	_btnReserveAimed->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnReserveAimed->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnReserveAuto->onMouseClick((ActionHandler)&BattlescapeState::btnReserveClick);
	_btnReserveAuto->onKeyboardPress((ActionHandler)&BattlescapeState::btnReserveClick, Options::keyBattleReserveAuto);
	_btnReserveAuto->setTooltip("STR_RESERVE_TIME_UNITS_FOR_AUTO_SHOT");
	_btnReserveAuto->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnReserveAuto->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnReserveKneel->onMouseClick((ActionHandler)&BattlescapeState::btnReserveKneelClick);
	_btnReserveKneel->onKeyboardPress((ActionHandler)&BattlescapeState::btnReserveKneelClick, Options::keyBattleReserveKneel);
	_btnReserveKneel->setTooltip("STR_RESERVE_TIME_UNITS_FOR_KNEEL");
	_btnReserveKneel->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnReserveKneel->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);
	_btnReserveKneel->allowToggleInversion();

	_btnZeroTUs->onMouseClick((ActionHandler)&BattlescapeState::btnZeroTUsClick, SDL_BUTTON_RIGHT);
	_btnZeroTUs->onKeyboardPress((ActionHandler)&BattlescapeState::btnZeroTUsClick, Options::keyBattleZeroTUs);
	_btnZeroTUs->setTooltip("STR_EXPEND_ALL_TIME_UNITS");
	_btnZeroTUs->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
	_btnZeroTUs->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);
	_btnZeroTUs->allowClickInversion();

	// shortcuts without a specific button
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnReloadClick, Options::keyBattleReload);
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnSelectMusicTrackClick, Options::keySelectMusicTrack);
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnPersonalLightingClick, Options::keyBattlePersonalLighting);
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnPersonalIndividualLightingClick, Options::QOL::ToggleInvidualLighting);
	_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnNightVisionClick, Options::keyNightVisionToggle);
	//_btnStats->onKeyboardPress((ActionHandler)&BattlescapeState::btnTouchButtonsClick, SDLK_t); // for debugging only

	// automatic night vision
	if (_save->getGlobalShade() > Options::oxceAutoNightVisionThreshold)
	{
		bool ignore = (enviro && enviro->ignoreAutoNightVisionUserSetting());
		if (!ignore)
		{
			// turn personal lights off
			//_save->getTileEngine()->togglePersonalLighting();
			// turn night vision on
			_map->enableNightVision();
		}
	}

	SDLKey buttons[] = {Options::keyBattleCenterEnemy1,
						Options::keyBattleCenterEnemy2,
						Options::keyBattleCenterEnemy3,
						Options::keyBattleCenterEnemy4,
						Options::keyBattleCenterEnemy5,
						Options::keyBattleCenterEnemy6,
						Options::keyBattleCenterEnemy7,
						Options::keyBattleCenterEnemy8,
						Options::keyBattleCenterEnemy9,
						Options::keyBattleCenterEnemy10};
	for (int i = 0; i < VISIBLE_MAX; ++i)
	{
		std::ostringstream tooltip;
		_btnVisibleUnit[i]->onMouseClick((ActionHandler)&BattlescapeState::btnVisibleUnitClick);
		_btnVisibleUnit[i]->onMouseClick((ActionHandler)&BattlescapeState::btnVisibleUnitClick, SDL_BUTTON_RIGHT);
		_btnVisibleUnit[i]->onKeyboardPress((ActionHandler)&BattlescapeState::btnVisibleUnitClick, buttons[i]);
		tooltip << "STR_CENTER_ON_ENEMY_" << (i+1);
		_txtVisibleUnitTooltip[i] = tooltip.str();
		_btnVisibleUnit[i]->setTooltip(_txtVisibleUnitTooltip[i]);
		_btnVisibleUnit[i]->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipIn);
		_btnVisibleUnit[i]->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);
		_numVisibleUnit[i]->setColor(_indicatorTextColor);
		_numVisibleUnit[i]->setValue(i+1);
	}
	_txtVisibleUnitTooltip[VISIBLE_MAX] = "STR_CENTER_ON_WOUNDED_FRIEND";
	_txtVisibleUnitTooltip[VISIBLE_MAX+1] = "STR_CENTER_ON_DIZZY_FRIEND";

	_warning->setColor(_game->getMod()->getInterface("battlescape")->getElement("warning")->color2);
	_warning->setTextColor(_game->getMod()->getInterface("battlescape")->getElement("warning")->color);
	_btnLaunch->onMouseClick((ActionHandler)&BattlescapeState::btnLaunchClick);
	_btnPsi->onMouseClick((ActionHandler)&BattlescapeState::btnPsiClick);

	_btnSpecial->onMouseClick((ActionHandler)&BattlescapeState::btnSpecialClick);
	_btnSpecial->onMouseClick((ActionHandler)&BattlescapeState::btnSpecialClick, SDL_BUTTON_MIDDLE);
	_btnSpecial->onKeyboardPress((ActionHandler)&BattlescapeState::btnSpecialClick, Options::keyBattleUseSpecial);
	_btnSpecial->setTooltip("STR_USE_SPECIAL_ITEM");
	_btnSpecial->onMouseIn((ActionHandler)&BattlescapeState::txtTooltipInExtraSpecial);
	_btnSpecial->onMouseOut((ActionHandler)&BattlescapeState::txtTooltipOut);

	_btnSkills->onMouseClick((ActionHandler)&BattlescapeState::btnSkillsClick);
	_btnSkills->onKeyboardPress((ActionHandler)&BattlescapeState::btnSkillsClick, Options::keyBattleUseSpecial);

	_btnCtrl->onMouseClick((ActionHandler)&BattlescapeState::btnCtrlClick);
	_btnAlt->onMouseClick((ActionHandler)&BattlescapeState::btnAltClick);
	_btnShift->onMouseClick((ActionHandler)&BattlescapeState::btnShiftClick);
	_btnRMB->onMouseClick((ActionHandler)&BattlescapeState::btnRMBClick);
	_btnMMB->onMouseClick((ActionHandler)&BattlescapeState::btnMMBClick);

	_btnCtrl->allowToggleInversion();
	_btnAlt->allowToggleInversion();
	_btnShift->allowToggleInversion();
	_btnRMB->allowToggleInversion();
	_btnMMB->allowToggleInversion();

	_btnCtrl->setVisible(false);
	_btnAlt->setVisible(false);
	_btnShift->setVisible(false);
	_btnRMB->setVisible(false);
	_btnMMB->setVisible(false);

	_txtName->setHighContrast(true);

	_barTimeUnits->setScale(1.0);
	_barEnergy->setScale(1.0);
	_barHealth->setScale(1.0);
	_barMorale->setScale(1.0);
	if (_manaBarVisible)
	{
		_barMana->setScale(1.0);
	}

	_txtDebug->setColor(Palette::blockOffset(8));
	_txtDebug->setHighContrast(true);

	_txtTooltip->setHighContrast(true);

	_btnReserveNone->setGroup(&_reserve);
	_btnReserveSnap->setGroup(&_reserve);
	_btnReserveAimed->setGroup(&_reserve);
	_btnReserveAuto->setGroup(&_reserve);

	// Set music
	if (!Options::oxcePlayBriefingMusicDuringEquipment)
	{
		if (_save->getMusic().empty())
		{
			_game->getMod()->playMusic("GMTACTIC");
		}
		else
		{
			_game->getMod()->playMusic(_game->getMod()->getBattleMusicName(_save->getMusic()));
		}
	}

	_animTimer = new Timer(DEFAULT_ANIM_SPEED, true);
	_animTimer->onTimer((StateHandler)&BattlescapeState::animate);

	_gameTimer = new Timer(DEFAULT_ANIM_SPEED, true);
	_gameTimer->onTimer((StateHandler)&BattlescapeState::handleState);

	// BattlescapeGame can already report casualties during construction.
	if (const auto *rules = _game->getMod()->getInterface("killLog", false))
	{
		if (const auto *style = rules->getElementOptional("feed"))
		{
			_killLog = std::make_unique<KillLog>(_game, *style);
		}
	}
	_battleGame = new BattlescapeGame(_save, this);

	_barHealthColor = _barHealth->getColor();
}

void BattlescapeState::recordCasualty(const BattleUnit *attacker, const BattleUnit &victim, const std::string &weapon, bool stunned)
{
	if (_killLog)
	{
		_killLog->record(attacker, victim, weapon, stunned);
	}
}

void BattlescapeState::blit()
{
	State::blit();
	if (_killLog)
	{
		auto *screen = _game->getScreen()->getSurface();
		int right = screen->w;
		for (auto *button : {_btnLaunch, _btnPsi, _btnSpecial, _btnSkills})
		{
			if (button->getVisible())
			{
				right = std::min(right, button->getX());
			}
		}
		_killLog->blit(screen, _palette, right);
	}
}

/**
 * Deletes the battlescapestate.
 */
BattlescapeState::~BattlescapeState()
{
	Timer::hdFrameSkip = 0;
	delete _animTimer;
	delete _gameTimer;
	delete _battleGame;

	resetPalettes();

	if (_stageToMenu)
	{
		// the next stage was refused twice and the player is in the main menu (stageRefused): the campaign whose battle
		// was taken apart goes now, when nothing of that battle is on the call stack any more - left alive, it was a
		// battle without its screen, and the next load from the menu went through the pointer to this screen
		_game->setSavedGame(0);
	}
}

bool BattlescapeState::resetPalettes()
{
	if (_paletteResetNeeded)
	{
		restorePalettes(_game->getMod());
		_paletteResetNeeded = false;
		return true;
	}
	return false;
}

void BattlescapeState::restorePalettes(Mod *mod)
{
	// HD render: the frames go back to their own colours (read again from their files)
	HdPaletteShift::remove();
	// "BACKUP_PAL_x" keeps the colours of "PAL_x". The names are compared in place, not built: this also runs when
	// a rejected load is undone, and that must not need memory
	const auto &palettes = mod->getPalettes();
	for (auto& backupPal : palettes)
	{
		if (backupPal.first.compare(0, 11, "BACKUP_PAL_") != 0 || !backupPal.second)
		{
			continue;
		}
		for (auto& origPal : palettes)
		{
			if (origPal.first.size() + 7 == backupPal.first.size() && backupPal.first.compare(7, std::string::npos, origPal.first) == 0)
			{
				origPal.second->copyFrom(backupPal.second);
				break;
			}
		}
	}
}

void BattlescapeState::applyPaletteTransformations()
{
	auto* enviro = _save->getEnviroEffects();
	if (enviro)
	{
		for (auto& change : enviro->getPaletteTransformations())
		{
			Palette *origPal = _game->getMod()->getPalette(change.first, false);
			Palette *newPal = _game->getMod()->getPalette(change.second, false);
			if (origPal && newPal)
			{
				origPal->copyFrom(newPal);
				_paletteResetNeeded = true;
			}
		}
	}
}

void BattlescapeState::reapplyPalettes()
{
	applyPaletteTransformations();
	syncHdPaletteShift(_game, _save, _paletteResetNeeded);
}

/**
 * Initializes the battlescapestate.
 */
void BattlescapeState::init()
{
	// HD render: a screen over the battle that took its own size (maximizeInfoScreens, the options, a briefing) leaves the
	// world scale derived from the display, while the map draws at the sprites' (it shrank into the corner, XP-000656)
	_game->getScreen()->setWorldScale(Map::hdScale(_game));
	// HD render: the sprite drawing mode may have been changed in the options
	if (_map->getHdMode() != Options::oxceHdMode)
	{
		_map->setHdMode(Options::oxceHdMode);
		syncHdPaletteShift(_game, _save, _paletteResetNeeded);
	}
	if (_paletteResetRequested)
	{
		_paletteResetRequested = false;

		resetPalettes();
		_save->setPaletteByDepth(this);
		for (auto* surface : _surfaces)
		{
			surface->setPalette(_palette);
		}
	}

	if (_save->getAmbientSound() != Mod::NO_SOUND)
	{
		_game->getMod()->getSoundByDepth(_save->getDepth(), _save->getAmbientSound())->loop();
		_game->setVolume(Options::soundVolume, Options::musicVolume, Options::uiVolume);
	}

	State::init();
	_animTimer->start();
	_gameTimer->start();
	_map->setFocus(true);
	_map->draw();
	_battleGame->init();
	updateSoldierInfo();

	switch (_save->getTUReserved())
	{
	case BA_SNAPSHOT:
		_reserve = _btnReserveSnap;
		break;
	case BA_AIMEDSHOT:
		_reserve = _btnReserveAimed;
		break;
	case BA_AUTOSHOT:
		_reserve = _btnReserveAuto;
		break;
	default:
		_reserve = _btnReserveNone;
		break;
	}
	if (_firstInit && stageNotice)
	{
		// this is the battle that came back after its next stage was refused
		stageNotice = false;
		stageKeepOwner = _game->getSavedGame();
		popup(new InfoboxOKState(tr("STR_NEXT_STAGE_GENERATION_FAILED")));
	}
	if (_firstInit)
	{
		// Set music
		if (Options::oxcePlayBriefingMusicDuringEquipment)
		{
			if (_save->getMusic() == "")
			{
				_game->getMod()->playMusic("GMTACTIC");
			}
			else
			{
				_game->getMod()->playMusic(_game->getMod()->getBattleMusicName(_save->getMusic()));
			}
		}

		if (!playableUnitSelected())
		{
			selectNextPlayerUnit();
		}
		if (playableUnitSelected())
		{
			_battleGame->setupCursor();
			_map->getCamera()->centerOnPosition(_save->getSelectedUnit()->getPosition());
		}
		_firstInit = false;
		_btnReserveNone->setGroup(&_reserve);
		_btnReserveSnap->setGroup(&_reserve);
		_btnReserveAimed->setGroup(&_reserve);
		_btnReserveAuto->setGroup(&_reserve);
	}
	_txtTooltip->setText("");
	_btnReserveKneel->toggle(_save->getKneelReserved());
	_battleGame->setKneelReserved(_save->getKneelReserved());
	// the AI test bench doesn't autosave: its generated battle has a UFO without a mission, which can't be saved
	if (_autosave > 0 && !_save->isPreview() && !AiProbe::harness())
	{
		int currentTurn = _autosave;
		_autosave = 0;
		if (_game->getSavedGame()->isIronman())
		{
			_game->pushState(new SaveGameState(OPT_BATTLESCAPE, SAVE_IRONMAN, _palette));
		}
		else if (Options::autosave && !Options::oxceNoBattleSaves)
		{
			_game->pushState(new SaveGameState(OPT_BATTLESCAPE, SAVE_AUTO_BATTLESCAPE, _palette, currentTurn));
		}
	}
}

/**
 * Runs the timers and handles popups.
 */
void BattlescapeState::think()
{
	static bool popped = false;
	if (_stageRefused)
	{
		State::think();
		return;
	}

	// HD interface: the panel's arrow is there while the panel is the modern one; the panel slides to where it goes
	const bool panelArrow = Options::oxceHdPanelHide && HdBattleHud::on();
	if (_btnPanelHide->getVisible() != panelArrow)
	{
		_btnPanelHide->setVisible(panelArrow);
		if (!panelArrow)
		{
			_mouseOverPanelArrow = false;
			_panelTarget = 0;
			movePanel(0);
		}
	}
	// HD interface, oxceHdEnemyTurn: 1 a strip of text over the hidden movement screen in the enemy's turn, 2 a frame along
	// the screen's edge (red: the enemy, yellow: the neutrals) and the panel down for the turn, 3 the same with a progress
	// bar at the top right (XP-000285); picture and placement only
	{
		const int side = _save->getSide();
		const bool otherTurn = side != FACTION_PLAYER;
		const int mode = Options::oxceHdEnemyTurn;
		HdTurnMark::Kind kind = HdTurnMark::NONE;
		if (otherTurn && HdUi::active())
		{
			if (mode == 1 && side == FACTION_HOSTILE && _map->isHiddenScreenShown())
			{
				kind = HdTurnMark::STRIP;
			}
			else if (mode == 2 || mode == 3)
			{
				kind = side == FACTION_HOSTILE ? HdTurnMark::FRAME_ENEMY : HdTurnMark::FRAME_NEUTRAL;
			}
		}
		if (kind == HdTurnMark::STRIP || kind == HdTurnMark::FRAME_ENEMY)
		{
			_hdTurnMark->setText(tr("STR_HD_ENEMY_TURN_STRIP")); // the frame's own line: over the bar, the enemy's turn only
		}
		_hdTurnMark->setKind(kind);
		_hdTurnMark->setBar(mode == 3, _aiProgress);
		// the bar stands at the bottom centre: above the panel while the panel is in the way (debug mode keeps it up)
		_hdTurnMark->setLift(_icons->getHeight() - _panelShift);
		_hdTurnMark->setVisible(kind != HdTurnMark::NONE);
		// in debug mode the enemy's side is played by the AI test rig, not by the player at the panel: the panel stays up
		const bool debugMode = _save->getDebugMode();
		if (otherTurn != _wasOtherTurn)
		{
			_wasOtherTurn = otherTurn;
			_aiProgress = 0;
			if (otherTurn && mode >= 2 && HdBattleHud::on() && _panelTarget == 0 && !debugMode)
			{
				_panelAutoHid = true;
				_panelTarget = _icons->getHeight();
				_panelMovedAt = SDL_GetTicks();
			}
			else if (!otherTurn && _panelAutoHid)
			{
				_panelAutoHid = false;
				_panelTarget = 0;
				_panelMovedAt = SDL_GetTicks();
			}
		}
		else if (debugMode && _panelAutoHid)
		{
			// debug mode switched on in the middle of the turn: bring back the panel the frame slid down
			_panelAutoHid = false;
			_panelTarget = 0;
			_panelMovedAt = SDL_GetTicks();
		}
	}
	if (_panelShift != _panelTarget)
	{
		const Uint32 now = SDL_GetTicks();
		// the whole way in about a sixth of a second, whatever the frame rate
		const int step = std::max(1, (int)((now - _panelMovedAt) * _icons->getHeight() / 160));
		_panelMovedAt = now;
		movePanel(_panelTarget > _panelShift ? std::min(_panelTarget, _panelShift + step) : std::max(_panelTarget, _panelShift - step));
	}

	if (_gameTimer->isRunning())
	{
		if (_popups.empty())
		{
			State::think();
			AiProbe::think(this, _save);
			int ret = _battleGame->think();
			if (ret > -1)
			{
				_map->refreshAIProgress(100 - ret); // progress = 100 - ret;
				_aiProgress = 100 - ret; // the same number for the HD frame's bar (oxceHdEnemyTurn 3), picture only
			}
			_animTimer->think(this, 0);
			_gameTimer->think(this, 0);
			if (popped)
			{
				_battleGame->handleNonTargetAction();
				popped = false;
			}
		}
		else
		{
			// Handle popups
			_game->pushState(*_popups.begin());
			_popups.erase(_popups.begin());
			popped = true;
			return;
		}
	}
}

/**
 * Processes any mouse moving over the map.
 * @param action Pointer to an action.
 */
void BattlescapeState::mapOver(Action *action)
{
	if (_isMouseScrolling && action->getDetails()->type == SDL_MOUSEMOTION)
	{
		// The following is the workaround for a rare problem where sometimes
		// the mouse-release event is missed for any reason.
		// (checking: is the dragScroll-mouse-button still pressed?)
		// However if the SDL is also missed the release event, then it is to no avail :(
		if ((SDL_GetMouseState(0,0)&SDL_BUTTON(Options::battleDragScrollButton)) == 0)
		{ // so we missed again the mouse-release :(
			// Check if we have to revoke the scrolling, because it was too short in time, so it was a click
			if ((!_mouseMovedOverThreshold) && ((int)(SDL_GetTicks() - _mouseScrollingStartTime) <= (Options::dragScrollTimeTolerance)))
			{
				_map->getCamera()->setMapOffset(_mapOffsetBeforeMouseScrolling);
			}
			_isMouseScrolled = _isMouseScrolling = false;
			stopScrolling(action);
			return;
		}

		_isMouseScrolled = true;

		if (Options::touchEnabled == false)
		{
			// Set the mouse cursor back
			SDL_EventState(SDL_MOUSEMOTION, SDL_IGNORE);
			SDL_WarpMouse(_game->getScreen()->getWidth() / 2, _game->getScreen()->getHeight() / 2 - _map->getIconHeight() / 2);
			SDL_EventState(SDL_MOUSEMOTION, SDL_ENABLE);
		}

		// Check the threshold
		_totalMouseMoveX += action->getDetails()->motion.xrel;
		_totalMouseMoveY += action->getDetails()->motion.yrel;
		if (!_mouseMovedOverThreshold)
		{
			_mouseMovedOverThreshold = ((std::abs(_totalMouseMoveX) > Options::dragScrollPixelTolerance) || (std::abs(_totalMouseMoveY) > Options::dragScrollPixelTolerance));
		}

		// Scrolling
		// (mouse deltas are in base pixels, the camera scrolls in world pixels = k times base;
		// with the battle view zoom the view has zx, zy times fewer pixels than the screen)
		const int k = _map->getScale();
		const double zx = (double)_map->getWidth() / _map->getViewWidth(), zy = (double)_map->getHeight() / _map->getViewHeight();
		if (Options::battleDragScrollInvert)
		{
			_map->getCamera()->setMapOffset(_mapOffsetBeforeMouseScrolling);
			int scrollX = -(int)((double)_totalMouseMoveX / action->getXScale());
			int scrollY = -(int)((double)_totalMouseMoveY / action->getYScale());
			const int stepX = _map->getCamera()->viewStep(scrollX), stepY = _map->getCamera()->viewStep(scrollY);
			Position delta2 = _map->getCamera()->getMapOffset();
			_map->getCamera()->scrollXY(stepX, stepY, true);
			delta2 = _map->getCamera()->getMapOffset() - delta2;

			// Keep the limits...
			if (stepX != delta2.x || stepY != delta2.y)
			{
				_totalMouseMoveX = -(int) ((double)delta2.x / k * zx * action->getXScale());
				_totalMouseMoveY = -(int) ((double)delta2.y / k * zy * action->getYScale());
			}

			if (Options::touchEnabled == false)
			{
				action->getDetails()->motion.x = _xBeforeMouseScrolling;
				action->getDetails()->motion.y = _yBeforeMouseScrolling;
			}
			_map->setCursorType(CT_NONE);
		}
		else
		{
			Position delta = _map->getCamera()->getMapOffset();
			_map->getCamera()->setMapOffset(_mapOffsetBeforeMouseScrolling);
			int scrollX = (int)((double)_totalMouseMoveX / action->getXScale());
			int scrollY = (int)((double)_totalMouseMoveY / action->getYScale());
			const int stepX = _map->getCamera()->viewStep(scrollX), stepY = _map->getCamera()->viewStep(scrollY);
			Position delta2 = _map->getCamera()->getMapOffset();
			_map->getCamera()->scrollXY(stepX, stepY, true);
			delta2 = _map->getCamera()->getMapOffset() - delta2;
			delta = _map->getCamera()->getMapOffset() - delta;

			// Keep the limits...
			if (stepX != delta2.x || stepY != delta2.y)
			{
				_totalMouseMoveX = (int) ((double)delta2.x / k * zx * action->getXScale());
				_totalMouseMoveY = (int) ((double)delta2.y / k * zy * action->getYScale());
			}

			int barWidth = _game->getScreen()->getCursorLeftBlackBand();
			int barHeight = _game->getScreen()->getCursorTopBlackBand();
			int cursorX = _cursorPosition.x + Round((double)delta.x / k * zx * action->getXScale());
			int cursorY = _cursorPosition.y + Round((double)delta.y / k * zy * action->getYScale());
			_cursorPosition.x = Clamp(cursorX, barWidth, _game->getScreen()->getWidth() - barWidth - (int)(Round(action->getXScale())));
			_cursorPosition.y = Clamp(cursorY, barHeight, _game->getScreen()->getHeight() - barHeight - (int)(Round(action->getYScale())));

			if (Options::touchEnabled == false)
			{
				action->getDetails()->motion.x = _cursorPosition.x;
				action->getDetails()->motion.y = _cursorPosition.y;
			}
		}

		// We don't want to look the mouse-cursor jumping :)
		_game->getCursor()->handle(action);
	}
}

/**
 * Processes any presses on the map.
 * @param action Pointer to an action.
 */
void BattlescapeState::mapPress(Action *action)
{
	// don't handle mouseclicks over the buttons (it overlaps with map surface)
	if (getMouseOverIcons()) return;

	if (action->getDetails()->button.button == Options::battleDragScrollButton)
	{
		_isMouseScrolling = true;
		_isMouseScrolled = false;
		SDL_GetMouseState(&_xBeforeMouseScrolling, &_yBeforeMouseScrolling);
		_mapOffsetBeforeMouseScrolling = _map->getCamera()->getMapOffset();
		if (!Options::battleDragScrollInvert && _cursorPosition.z == 0)
		{
			_cursorPosition.x = action->getDetails()->motion.x;
			_cursorPosition.y = action->getDetails()->motion.y;
			// the Z is irrelevant to our mouse position, but we can use it as a boolean to check if the position is set or not
			_cursorPosition.z = 1;
		}
		_totalMouseMoveX = 0; _totalMouseMoveY = 0;
		_mouseMovedOverThreshold = false;
		_mouseScrollingStartTime = SDL_GetTicks();
	}
}

/**
 * Processes any clicks on the map to
 * command units.
 * @param action Pointer to an action.
 */
void BattlescapeState::mapClick(Action *action)
{
	// The following is the workaround for a rare problem where sometimes
	// the mouse-release event is missed for any reason.
	// However if the SDL is also missed the release event, then it is to no avail :(
	// (this part handles the release if it is missed and now an other button is used)
	if (_isMouseScrolling)
	{
		if (action->getDetails()->button.button != Options::battleDragScrollButton
		&& (SDL_GetMouseState(0,0)&SDL_BUTTON(Options::battleDragScrollButton)) == 0)
		{   // so we missed again the mouse-release :(
			// Check if we have to revoke the scrolling, because it was too short in time, so it was a click
			if ((!_mouseMovedOverThreshold) && ((int)(SDL_GetTicks() - _mouseScrollingStartTime) <= (Options::dragScrollTimeTolerance)))
			{
				_map->getCamera()->setMapOffset(_mapOffsetBeforeMouseScrolling);
			}
			_isMouseScrolled = _isMouseScrolling = false;
			stopScrolling(action);
		}
	}

	// DragScroll-Button release: release mouse-scroll-mode
	if (_isMouseScrolling)
	{
		// While scrolling, other buttons are ineffective
		if (action->getDetails()->button.button == Options::battleDragScrollButton)
		{
			_isMouseScrolling = false;
			stopScrolling(action);
		}
		else
		{
			return;
		}
		// Check if we have to revoke the scrolling, because it was too short in time, so it was a click
		if ((!_mouseMovedOverThreshold) && ((int)(SDL_GetTicks() - _mouseScrollingStartTime) <= (Options::dragScrollTimeTolerance)))
		{
			_isMouseScrolled = false;
			stopScrolling(action);
		}
		if (_isMouseScrolled) return;
	}

	// right-click aborts walking state
	if (_game->isRightClick(action))
	{
		if (_battleGame->cancelCurrentAction())
		{
			return;
		}
	}

	// don't handle mouseclicks over the buttons (it overlaps with map surface)
	if (getMouseOverIcons()) return;


	// gentle mode: no click into a tile of a picture still on its way (a fraction of a second)
	if (_map->getCamera()->isGliding()) return;

	// don't accept leftclicks if there is no cursor or there is an action busy
	if (_map->getCursorType() == CT_NONE || _battleGame->isBusy()) return;

	Position pos;
	_map->getSelectorPosition(&pos);

	if (_save->getDebugMode())
	{
		std::ostringstream ss;
		ss << "Clicked " << pos;
		debug(ss.str());
	}

	if (_save->getTile(pos) != 0) // don't allow to click into void
	{
		if (_game->isRightClick(action, true) && playableUnitSelected())
		{
			_battleGame->secondaryAction(pos);
		}
		else if (_game->isLeftClick(action, true))
		{
			_battleGame->primaryAction(pos);
		}
		else if (_game->isMiddleClick(action, true))
		{
			_battleGame->cancelCurrentAction();
			BattleUnit *bu = _save->selectUnit(pos);
			if (bu && (bu->getVisible() || _save->getDebugMode()))
			{
				if (_save->getDebugMode() && _game->isCtrlPressed())
				{
					// mind probe
					popup(new UnitInfoState(bu, this, false, true));
				}
				else
				{
					_game->pushState(new AlienInventoryState(bu));
				}
			}
		}
	}
}

/**
 * Handles mouse entering the map surface.
 * @param action Pointer to an action.
 */
void BattlescapeState::mapIn(Action *)
{
	_isMouseScrolling = false;
	_map->setButtonsPressed(Options::battleDragScrollButton, false);
}

/**
 * Moves the selected unit up.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnUnitUpClick(Action *)
{
	if (playableUnitSelected() && _save->getPathfinding()->validateUpDown(_save->getSelectedUnit(), _save->getSelectedUnit()->getPosition(), Pathfinding::DIR_UP))
	{
		_battleGame->cancelAllActions();
		_battleGame->moveUpDown(_save->getSelectedUnit(), Pathfinding::DIR_UP);
	}
}

/**
 * Moves the selected unit down.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnUnitDownClick(Action *)
{
	if (playableUnitSelected() && _save->getPathfinding()->validateUpDown(_save->getSelectedUnit(), _save->getSelectedUnit()->getPosition(), Pathfinding::DIR_DOWN))
	{
		_battleGame->cancelAllActions();
		_battleGame->moveUpDown(_save->getSelectedUnit(), Pathfinding::DIR_DOWN);
	}
}

/**
 * Shows the next map layer.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnMapUpClick(Action *)
{
	if (_save->getSide() == FACTION_PLAYER || _save->getDebugMode())
		_map->getCamera()->up();
}

/**
 * Shows the previous map layer.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnMapDownClick(Action *)
{
	if (_save->getSide() == FACTION_PLAYER || _save->getDebugMode())
		_map->getCamera()->down();
}

/**
 * Shows the minimap.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnShowMapClick(Action *)
{
	//MiniMapState
	if (allowButtons())
		// the minimap's shade cap: vanilla 7, lowered by night vision and the debug vision modes
		_game->pushState (new MiniMapState (_map->getCamera(), _save, _map->reShadeMinimap(7)));
}

void BattlescapeState::toggleKneelButton(BattleUnit* unit)
{
	if (_btnKneel->isTFTDMode())
	{
		_btnKneel->toggle(unit && unit->isKneeled());
	}
	else
	{
		_game->getMod()->getSurfaceSet("KneelButton")->getFrame((unit && unit->isKneeled()) ? 1 : 0)->blitNShade(_btnKneel, 0, 0);
		// the HD panel draws a tile in place of these pixels: tell it the state the frame shows
		_btnKneel->setHdLit(unit && unit->isKneeled());
	}
}

/**
 * Toggles the current unit's kneel/standup status.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnKneelClick(Action *)
{
	if (allowButtons())
	{
		BattleUnit *bu = _save->getSelectedUnit();
		if (bu)
		{
			_battleGame->kneel(bu);
			toggleKneelButton(bu);

			// update any path preview when unit kneels
			if (_battleGame->getPathfinding()->isPathPreviewed())
			{
				_battleGame->getPathfinding()->refreshPath();
			}
		}
	}
}

/**
 * Goes to the soldier info screen.
 * Additionally resets TUs for current side in debug mode.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnInventoryClick(Action *)
{
	if (_save->isPreview())
	{
		return;
	}
#if 0
	if (_save->getDebugMode())
	{
		for (auto* bi : *_save->getUnits())
			if (bi->getOriginalFaction() == _save->getSide())
				bi->prepareNewTurn();
		updateSoldierInfo();
	}
#endif
	if (playableUnitSelected()
		&& (_save->getSelectedUnit()->hasInventory() || _save->getDebugMode()))
	{
		_battleGame->cancelAllActions();
		_game->pushState(new InventoryState(true, this, 0));
	}
}

/**
 * Centers on the currently selected soldier.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnCenterClick(Action *)
{
	if (playableUnitSelected())
	{
		_map->getCamera()->centerOnPosition(_save->getSelectedUnit()->getPosition());
		_map->refreshSelectorPosition();
	}
}

/**
 * Selects the next soldier.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnNextSoldierClick(Action *action)
{
	if (_game->isRightClick(action, true))
	{
		btnPrevSoldierClick(action);
		return;
	}

	if (allowButtons())
	{
		selectNextPlayerUnit(true, false);
		_map->refreshSelectorPosition();
	}
}

/**
 * Disables reselection of the current soldier and selects the next soldier.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnNextStopLClick(Action *)
{
	if (allowButtons())
	{
		// vanilla: next by ID + don't reselect
		_save->setUndoUnit(_save->getSelectedUnit());
		selectNextPlayerUnit(true, true);
		_map->refreshSelectorPosition();
	}
}

/**
 * Disables reselection of the current soldier and selects the next soldier (by distance).
 * @param action Pointer to an action.
 */
void BattlescapeState::btnNextStopMClick(Action *)
{
	if (allowButtons())
	{
		// OXCE: next by distance + don't reselect
		_save->setUndoUnit(_save->getSelectedUnit());
		selectNextPlayerUnit(true, true, false, true, true);
		_map->refreshSelectorPosition();
	}
}

/**
 * Selects the previous soldier (last marked as don't reselect).
 * @param action Pointer to an action.
 */
void BattlescapeState::btnNextStopRClick(Action *)
{
	if (allowButtons())
	{
		// OXCE: previous unit (last marked as don't reselect)
		BattleUnit* candidate = _save->getUndoUnit();
		if (candidate && candidate->isSelectable(_save->getSide(), false, false))
		{
			candidate->allowReselect();
			_save->setSelectedUnit(candidate);
			_save->setUndoUnit(nullptr);

			updateSoldierInfo();
			if (candidate && !_game->isShiftPressed(true)) _map->getCamera()->focusOn(candidate->getPosition());
			_battleGame->cancelAllActions();
			_battleGame->getCurrentAction()->actor = candidate;
			_battleGame->setupCursor();

			_map->refreshSelectorPosition();
		}
	}
}

/**
 * Selects next soldier.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnPrevSoldierClick(Action *)
{
	if (allowButtons())
	{
		selectPreviousPlayerUnit(true);
		_map->refreshSelectorPosition();
	}
}

/**
 * Selects the next soldier.
 * @param checkReselect When true, don't select a unit that has been previously flagged.
 * @param setReselect When true, flag the current unit first.
 * @param checkInventory When true, don't select a unit that has no inventory.
 */
void BattlescapeState::selectNextPlayerUnit(bool checkReselect, bool setReselect, bool checkInventory, bool checkFOV, bool byDistance)
{
	if (allowButtons())
	{
		BattleUnit *unit = byDistance
			? _save->selectNextPlayerUnitByDistance(checkReselect, setReselect, checkInventory)
			: _save->selectNextPlayerUnit(checkReselect, setReselect, checkInventory);
		updateSoldierInfo(checkFOV);
		if (unit && !_game->isShiftPressed(true)) _map->getCamera()->focusOn(unit->getPosition());
		_battleGame->cancelAllActions();
		_battleGame->getCurrentAction()->actor = unit;
		_battleGame->setupCursor();
	}
}

/**
 * Selects the previous soldier.
 * @param checkReselect When true, don't select a unit that has been previously flagged.
 * @param setReselect When true, flag the current unit first.
 * @param checkInventory When true, don't select a unit that has no inventory.
 */
void BattlescapeState::selectPreviousPlayerUnit(bool checkReselect, bool setReselect, bool checkInventory)
{
	if (allowButtons())
	{
		BattleUnit *unit = _save->selectPreviousPlayerUnit(checkReselect, setReselect, checkInventory);
		updateSoldierInfo();
		if (unit && !_game->isShiftPressed(true)) _map->getCamera()->focusOn(unit->getPosition());
		_battleGame->cancelAllActions();
		_battleGame->getCurrentAction()->actor = unit;
		_battleGame->setupCursor();
	}
}

/**
 * Shows/hides all map layers.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnShowLayersClick(Action *)
{
	if (Options::oxceLinks)
	{
		_game->pushState(new ExtendedBattlescapeLinksState(this, _save));
	}
	else
	{
		btnShowLayersClickOrig(nullptr);
	}
}

void BattlescapeState::btnShowLayersClickOrig(Action *)
{
	_numLayers->setValue(_map->getCamera()->toggleShowAllLayers());
}

/**
 * Opens the Ufopaedia.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnUfopaediaClick(Action *)
{
	if (allowButtons())
	{
		Ufopaedia::open(_game);
	}
}

/**
 * Shows options.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnHelpClick(Action *)
{
	if (_save->isPreview())
	{
		// Notes for future explorers:
		// 1. saving makes no sense
		// 2. loading could be enabled, but needs changes in the Game's _states management; make sure you know what you're doing!
		return;
	}

	if (allowButtons(true))
		_game->pushState(new PauseState(OPT_BATTLESCAPE));
}

/**
 * Requests the end of turn. This will add a 0 to the end of the state queue,
 * so all ongoing actions, like explosions are finished first before really switching turn.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnEndTurnClick(Action *)
{
	if (allowButtons())
	{
		// a decision of the player: a stage refused after it is a new refusal, not the same one again (see stageRefused)
		stageRefusals = 0;
		// Temporarily deactivate the touch buttons at the end of the player's turn
		toggleTouchButtons(true, false);

		// PEBCAK
		_map->getCamera()->stopKeyScrolling();

		_txtTooltip->setText("");
		_battleGame->requestEndTurn(false);
	}
}

/**
 * Aborts the game.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnAbortClick(Action *)
{
	stageRefusals = 0;
	if (_save->isPreview())
	{
		if (!_save->getCraftForPreview())
		{
			// base preview
			return;
		}
		// Notes for future explorers:
		// - there are craft, which can have multiple layouts (one is chosen randomly at the start of a battle)
		// - these layouts are not forced to be compatible
		// - thus custom craft deployment for one layout may not be compatible with another layout either
		// - so instead of having multiple custom deployments per craft, I decided to not support it for such craft at all
		// - if you want to add partial or full support for it... make sure you don't forget all the corner cases
		if (_save->getCraftForPreview()->getRules()->getBattlescapeTerrainData()->getMapBlocks()->size() > 1)
		{
			return;
		}
	}

	if (allowButtons())
		_game->pushState(new AbortMissionState(_save, this));
}

/**
 * Shows the selected soldier's info.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnStatsClick(Action *action)
{
	if (playableUnitSelected())
	{
		bool scroll = false;
		if (SCROLL_TRIGGER == Options::battleEdgeScroll &&
			SDL_MOUSEBUTTONUP == action->getDetails()->type && _game->isLeftClick(action))
		{
			int posX = action->getXMouse();
			int posY = action->getYMouse();
			if ((posX < (Camera::SCROLL_BORDER * action->getXScale()) && posX > 0)
				|| (posX > (_map->getWidth() / _map->getScale() - Camera::SCROLL_BORDER) * action->getXScale())
				|| (posY < (Camera::SCROLL_BORDER * action->getYScale()) && posY > 0)
				|| (posY > (_map->getHeight() / _map->getScale() - Camera::SCROLL_BORDER) * action->getYScale()))
				// To avoid handling this event as a click
				// on the stats button when the mouse is on the scroll-border
				scroll = true;
		}
		if (!scroll)
		{
			if (_game->isRightClick(action))
			{
				_save->setNameDisplay(!_save->isNameDisplay());
				updateSoldierInfo();
			}
			else
			{
				_battleGame->cancelAllActions();
				popup(new UnitInfoState(_save->getSelectedUnit(), this, false, false));
			}
		}
	}
}

/**
 * Shows an action popup menu. When clicked, creates the action.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnLeftHandItemClick(Action *action)
{
	if (playableUnitSelected())
	{
		// concession for touch devices:
		// click on the item to cancel action, and don't pop up a menu to select a new one
		// TODO: wrap this in an IFDEF ?
		if (_battleGame->getCurrentAction()->targeting)
		{
			_battleGame->cancelCurrentAction();
			return;
		}

		_battleGame->cancelCurrentAction();

		_save->getSelectedUnit()->setActiveLeftHand();
		_map->draw();

		bool rightClick = _game->isRightClick(action, true);
		if (rightClick)
		{
			bool isCtrl = _game->isCtrlPressed(true);
			_save->getSelectedUnit()->toggleLeftHandForReactions(isCtrl);
			return;
		}

		BattleItem *leftHandItem = _save->getSelectedUnit()->getLeftHandWeapon();
		if (!leftHandItem)
		{
			auto typesToCheck = {BT_MELEE, BT_PSIAMP, BT_FIREARM, BT_MEDIKIT, BT_SCANNER, BT_MINDPROBE};
			for (auto& type : typesToCheck)
			{
				leftHandItem = _save->getSelectedUnit()->getSpecialWeapon(type);
				if (leftHandItem && leftHandItem->getRules()->isSpecialUsingEmptyHand())
				{
					break;
				}
				leftHandItem = 0;
			}
		}
		bool middleClick = _game->isMiddleClick(action, true);
		handleItemClick(leftHandItem, middleClick);
	}
}

/**
 * Shows an action popup menu. When clicked, create the action.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnRightHandItemClick(Action *action)
{
	if (playableUnitSelected())
	{
		// concession for touch devices:
		// click on the item to cancel action, and don't pop up a menu to select a new one
		// TODO: wrap this in an IFDEF ?
		if (_battleGame->getCurrentAction()->targeting)
		{
			_battleGame->cancelCurrentAction();
			return;
		}

		_battleGame->cancelCurrentAction();

		_save->getSelectedUnit()->setActiveRightHand();
		_map->draw();

		bool rightClick = _game->isRightClick(action, true);
		if (rightClick)
		{
			bool isCtrl = _game->isCtrlPressed(true);
			_save->getSelectedUnit()->toggleRightHandForReactions(isCtrl);
			return;
		}

		BattleItem *rightHandItem = _save->getSelectedUnit()->getRightHandWeapon();
		if (!rightHandItem)
		{
			auto typesToCheck = {BT_MELEE, BT_PSIAMP, BT_FIREARM, BT_MEDIKIT, BT_SCANNER, BT_MINDPROBE};
			for (auto& type : typesToCheck)
			{
				rightHandItem = _save->getSelectedUnit()->getSpecialWeapon(type);
				if (rightHandItem && rightHandItem->getRules()->isSpecialUsingEmptyHand())
				{
					break;
				}
				rightHandItem = 0;
			}
		}
		bool middleClick = _game->isMiddleClick(action, true);
		handleItemClick(rightHandItem, middleClick);
	}
}

/**
 * Centers on the unit corresponding to this button.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnVisibleUnitClick(Action *action)
{
	int btnID = -1;

	// got to find out which button was pressed
	for (int i = 0; i < VISIBLE_MAX && btnID == -1; ++i)
	{
		if (action->getSender() == _btnVisibleUnit[i])
		{
			btnID = i;
		}
	}

	if (btnID != -1 && _game->isRightClick(action, true))
	{
		if (allowButtons())
		{
			auto* targetUnit = _visibleUnit[btnID];
			std::vector< std::pair<BattleUnit*, int> > sortSpotters;
			for (auto* unit : *_save->getUnits())
			{
				if (unit->isSelectable(_save->getSide(), false, false) && unit->hasVisibleUnit(targetUnit))
				{
					int tuPercent = unit->getBaseStats()->tu > 0 ? (unit->getTimeUnits() * 100 / unit->getBaseStats()->tu) : 0;
					sortSpotters.push_back(std::make_pair(unit, tuPercent));
				}
			}
			if (!sortSpotters.empty())
			{
				std::stable_sort(sortSpotters.begin(), sortSpotters.end(),
					[](const std::pair<BattleUnit*, int>& a, const std::pair<BattleUnit*, int>& b)
					{
						return a.second > b.second;
					}
				);
				// select the first (= with most TU percent left)
				_battleGame->cancelAllActions();
				Position position = sortSpotters.front().first->getPosition();
				_battleGame->primaryAction(position);
				_map->getCamera()->focusOn(position);
			}
		}
	}
	else if (btnID != -1)
	{
		Position position = _visibleUnit[btnID]->getPosition();
		if (position == TileEngine::invalid)
		{
			bool found = false;
			for (auto* unit : *_save->getUnits())
			{
				if (!unit->isOut())
				{
					for (const auto* invItem : *unit->getInventory())
					{
						if (invItem->getUnit() && invItem->getUnit() == _visibleUnit[btnID])
						{
							position = unit->getPosition(); // position of a unit that has the wounded unit in the inventory
							found = true;
							break;
						}
					}
				}
				if (found) break;
			}
		}
		_map->getCamera()->focusOn(position);
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}


void BattlescapeState::btnCtrlClick(Action* action)
{
	if (allowButtons())
	{
		_game->toggleCtrlPressedFlag();
		_btnCtrl->toggle(_game->getCtrlPressedFlag());
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

void BattlescapeState::btnAltClick(Action* action)
{
	if (allowButtons())
	{
		_game->toggleAltPressedFlag();
		_btnAlt->toggle(_game->getAltPressedFlag());
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

void BattlescapeState::btnShiftClick(Action* action)
{
	if (allowButtons())
	{
		_game->toggleShiftPressedFlag();
		_btnShift->toggle(_game->getShiftPressedFlag());
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

void BattlescapeState::btnRMBClick(Action* action)
{
	if (allowButtons())
	{
		_game->toggleRMBFlag();
		_btnRMB->toggle(_game->getRMBFlag());
		if (_game->getRMBFlag() && _game->getMMBFlag())
		{
			_game->toggleMMBFlag();
			_btnMMB->toggle(_game->getMMBFlag());
		}
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

void BattlescapeState::btnMMBClick(Action* action)
{
	if (allowButtons())
	{
		_game->toggleMMBFlag();
		_btnMMB->toggle(_game->getMMBFlag());
		if (_game->getRMBFlag() && _game->getMMBFlag())
		{
			_game->toggleRMBFlag();
			_btnRMB->toggle(_game->getRMBFlag());
		}
	}

	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

/**
 * Toggles touch buttons.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnTouchButtonsClick(Action *)
{
	if (allowButtons())
		toggleTouchButtons(false, false);
}

void BattlescapeState::toggleTouchButtons(bool deactivate, bool tryToReactivate)
{
	// Reset touch flags
	_game->resetTouchButtonFlags();

	// Reset touch buttons
	_btnCtrl->toggle(_game->getCtrlPressedFlag());
	_btnAlt->toggle(_game->getAltPressedFlag());
	_btnShift->toggle(_game->getShiftPressedFlag());
	_btnRMB->toggle(_game->getRMBFlag());
	_btnMMB->toggle(_game->getMMBFlag());

	if (tryToReactivate)
	{
		_touchButtonsEnabled = Options::oxceBattleTouchButtonsEnabled; // restore
	}
	else if (deactivate)
	{
		Options::oxceBattleTouchButtonsEnabled = _touchButtonsEnabled; // backup
		_touchButtonsEnabled = false;
	}
	else
	{
		_touchButtonsEnabled = !_touchButtonsEnabled;
		Options::oxceBattleTouchButtonsEnabled = _touchButtonsEnabled; // backup
	}

	_btnCtrl->setVisible(_touchButtonsEnabled);
	_btnAlt->setVisible(_touchButtonsEnabled);
	_btnShift->setVisible(_touchButtonsEnabled);
	_btnRMB->setVisible(_touchButtonsEnabled);
	_btnMMB->setVisible(_touchButtonsEnabled);
}


/**
 * Launches the blaster bomb.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnLaunchClick(Action *action)
{
	_battleGame->launchAction();
	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

/**
 * Uses psionics.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnPsiClick(Action *action)
{
	_battleGame->psiButtonAction();
	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

/**
 * Shows action menu for special weapons.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnSpecialClick(Action *action)
{
	if (playableUnitSelected())
	{
		// concession for touch devices:
		// click on the item to cancel action, and don't pop up a menu to select a new one
		// TODO: wrap this in an IFDEF ?
		if (_battleGame->getCurrentAction()->targeting)
		{
			_battleGame->cancelCurrentAction();
			return;
		}

		_battleGame->cancelCurrentAction();

		BattleType type;
		BattleItem *specialItem = _save->getSelectedUnit()->getSpecialIconWeapon(type);
		if (!specialItem)
		{
			// Note: this is a hack to access the soldier skills button via the same hotkey as the special weapon button
			if (_btnSkills->getVisible())
			{
				btnSkillsClick(action);
			}
			return;
		}

		_map->draw();
		bool middleClick = _game->isMiddleClick(action, true);
		handleItemClick(specialItem, middleClick);
	}
	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

/**
 * Shows action menu for the skills feature.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnSkillsClick(Action *action)
{
	if (playableUnitSelected() && !_battleGame->isBusy())
	{
		popup(new SkillMenuState(_battleGame->getCurrentAction(), _icons->getX(), _icons->getY() - _panelShift + 16));
	}
	action->getDetails()->type = SDL_NOEVENT; // consume the event
}

/**
 * Reserves time units.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnReserveClick(Action *action)
{
	if (allowButtons())
	{
		SDL_Event ev;
		ev.type = SDL_MOUSEBUTTONDOWN;
		ev.button.button = SDL_BUTTON_LEFT;
		Action a = Action(&ev, 0.0, 0.0, 0, 0);
		action->getSender()->mousePress(&a, this);

		if (_reserve == _btnReserveNone)
			_battleGame->setTUReserved(BA_NONE);
		else if (_reserve == _btnReserveSnap)
			_battleGame->setTUReserved(BA_SNAPSHOT);
		else if (_reserve == _btnReserveAimed)
			_battleGame->setTUReserved(BA_AIMEDSHOT);
		else if (_reserve == _btnReserveAuto)
			_battleGame->setTUReserved(BA_AUTOSHOT);

		// update any path preview
		if (_battleGame->getPathfinding()->isPathPreviewed())
		{
			_battleGame->getPathfinding()->refreshPath();
		}
	}
}

/**
 * Reloads the weapon in hand.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnReloadClick(Action *)
{
	if (playableUnitSelected() && _save->getSelectedUnit()->reloadAmmo())
	{
		_game->getMod()->getSoundByDepth(_save->getDepth(), _save->getSelectedUnit()->getReloadSound())->play(-1, getMap()->getSoundAngle(_save->getSelectedUnit()->getPosition()));
		updateSoldierInfo();
	}
}

/**
 * Opens the jukebox.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnSelectMusicTrackClick(Action *)
{
	if (allowButtons())
	{
		_game->pushState(new SelectMusicTrackState(SMT_BATTLESCAPE));
	}
}

/**
 * Toggles soldier's personal lighting.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnPersonalLightingClick(Action *)
{
	if (allowButtons())
		_save->getTileEngine()->togglePersonalLighting();
}

void BattlescapeState::btnPersonalIndividualLightingClick(Action* action)
{
	if (allowButtons())
		_save->getTileEngine()->togglePersonalIndividualLighting();
}

/**
 * Toggles night vision (purely cosmetic).
 * @param action Pointer to an action.
 */
void BattlescapeState::btnNightVisionClick(Action *action)
{
	if (allowButtons())
		_map->toggleNightVision();
}

/**
 * Determines whether a playable unit is selected. Normally only player side units can be selected, but in debug mode one can play with aliens too :)
 * Is used to see if action buttons will work.
 * @return Whether a playable unit is selected.
 */
bool BattlescapeState::playableUnitSelected()
{
	return _save->getSelectedUnit() != 0 && allowButtons();
}

/**
 * Draw hand item with ammo number.
 */
void BattlescapeState::drawItem(BattleItem* item, Surface* hand, std::vector<NumberText*> &ammoText, std::vector<NumberText*> &medikitText, NumberText *twoHandedText, bool drawReactionIndicator, bool drawNoReactionIndicator)
{
	hand->clear();
	HdItems::detach(hand);
	for (int slot = 0; slot < RuleItem::AmmoSlotMax; ++slot)
	{
		ammoText[slot]->setVisible(false);
	}
	for (int slot = 0; slot < RuleItem::MedikitSlots; ++slot)
	{
		medikitText[slot]->setVisible(false);
	}
	twoHandedText->setVisible(false);
	if (item)
	{
		const RuleItem *rule = item->getRules();
		if (!HdItems::attachHand(rule, item, _save, _save->getAnimFrame(), _game->getMod()->getSurfaceSet("BIGOBS.PCK"), hand))
		{
			rule->drawHandSprite(_game->getMod()->getSurfaceSet("BIGOBS.PCK"), hand, item, _save, _save->getAnimFrame());
		}
		for (int slot = 0; slot < RuleItem::AmmoSlotMax; ++slot)
		{
			if (item->isAmmoVisibleForSlot(slot))
			{
				BattleItem* ammo = item->getAmmoForSlot(slot);
				if (!ammo)
				{
					ammoText[slot]->setVisible(true);
					ammoText[slot]->setValue(0);
				}
				else
				{
					ammoText[slot]->setVisible(true);
					ammoText[slot]->setValue(ammo->getAmmoQuantity());
				}
			}
		}
		{
			static const std::vector<std::string> shieldItemTypes = {
				"STR_ENERGY_SHIELD_SMALL", "STR_REFRACTOR_SHIELD_SMALL",
				"STR_ARCANE_SHIELD_SMALL", "STR_ENERGY_MATRIX_SMALL",
				"AUX_ENERGY_SHIELD_FAKK", "AUX_GORGON_SHIELD", "STR_HELLFIST"
			};
			if (std::find(shieldItemTypes.begin(), shieldItemTypes.end(), rule->getType()) != shieldItemTypes.end())
			{
				ammoText[0]->setVisible(true);
				ammoText[0]->setValue(item->getAmmoQuantity());
			}
		}
		twoHandedText->setVisible(rule->isTwoHanded());
		twoHandedText->setColor(rule->isBlockingBothHands() ? _twoHandedRed : _twoHandedGreen);
		if (rule->getBattleType() == BT_MEDIKIT)
		{
			medikitText[0]->setVisible(true);
			medikitText[0]->setValue(item->getPainKillerQuantity());
			medikitText[1]->setVisible(true);
			medikitText[1]->setValue(item->getStimulantQuantity());
			medikitText[2]->setVisible(true);
			medikitText[2]->setValue(item->getHealQuantity());
		}

		// primed grenade indicator (static)
		/*
		if (item->getFuseTimer() >= 0)
		{
			Surface *tempSurface = _game->getMod()->getSurfaceSet("SCANG.DAT")->getFrame(6);
			tempSurface->setX((RuleInventory::HAND_W - rule->getInventoryWidth()) * RuleInventory::SLOT_W / 2);
			tempSurface->setY((RuleInventory::HAND_H - rule->getInventoryHeight()) * RuleInventory::SLOT_H / 2);
			tempSurface->blit(hand);
		}
		*/
		// primed grenade indicator (animated)
		if (item->getFuseTimer() >= 0)
		{
			const int Pulsate[8] = { 0, 1, 2, 3, 4, 3, 2, 1 };
			Surface *tempSurface = _game->getMod()->getSurfaceSet("SCANG.DAT")->getFrame(6);
			int x = (RuleInventory::HAND_W - rule->getInventoryWidth()) * RuleInventory::SLOT_W / 2;
			int y = (RuleInventory::HAND_H - rule->getInventoryHeight()) * RuleInventory::SLOT_H / 2;
			tempSurface->blitNShade(hand, x, y, Pulsate[_save->getAnimFrame() % 8], false, item->isFuseEnabled() ? 0 : 32);
		}
	}
	if (drawReactionIndicator)
	{
 		if (Surface* reactionIndicator = _game->getMod()->getSurface("reactionIndicator", false))
		{
			reactionIndicator->blitNShade(hand, 0, 0);
		}
		else
		{
			Surface* tempSurface = _game->getMod()->getSurfaceSet("SCANG.DAT")->getFrame(0);
			tempSurface->blitNShade(hand, 28, 0);
		}
	}
	if (drawNoReactionIndicator)
	{
		if (Surface* noReactionIndicator = _game->getMod()->getSurface("noReactionIndicator", false))
		{
			noReactionIndicator->blitNShade(hand, 0, 0);
		}
		else
		{
			Surface* tempSurface = _game->getMod()->getSurfaceSet("SCANG.DAT")->getFrame(6); // red dot
			tempSurface->blitNShade(hand, 28, 0);
		}
	}
}

/**
 * Draw both hands sprites.
 */
void BattlescapeState::drawHandsItems()
{
	BattleUnit *battleUnit = _battleGame->playableUnitSelected() ? _save->getSelectedUnit() : nullptr;
	bool left = false;
	bool right = false;
	bool left2 = false;
	bool right2 = false;
	BattleItem* leftHandItem = nullptr;
	BattleItem* rightHandItem = nullptr;
	if (battleUnit)
	{
		left = battleUnit->isLeftHandPreferredForReactions();
		right = battleUnit->isRightHandPreferredForReactions();
		left2 = battleUnit->isLeftHandDisabledForReactions();
		right2 = battleUnit->isRightHandDisabledForReactions();
		leftHandItem = battleUnit->getLeftHandWeapon();
		rightHandItem = battleUnit->getRightHandWeapon();
		if (!leftHandItem || !rightHandItem)
		{
			// even if both hands are empty, draw the special item just in one hand
			BattleItem** emptyHandItemPtr = leftHandItem ? &rightHandItem : &leftHandItem;
			auto typesToCheck = { BT_MELEE, BT_PSIAMP, BT_FIREARM, BT_MEDIKIT, BT_SCANNER, BT_MINDPROBE };
			for (auto& type : typesToCheck)
			{
				*emptyHandItemPtr = battleUnit->getSpecialWeapon(type);
				if (*emptyHandItemPtr && (*emptyHandItemPtr)->getRules()->showSpecialInEmptyHand() && (*emptyHandItemPtr)->getRules()->isSpecialUsingEmptyHand())
				{
					break;
				}
				*emptyHandItemPtr = nullptr;
			}
		}
	}
	drawItem(leftHandItem, _btnLeftHandItem, _numAmmoLeft, _numMedikitLeft, _numTwoHandedIndicatorLeft, left, left2);
	drawItem(rightHandItem, _btnRightHandItem, _numAmmoRight, _numMedikitRight, _numTwoHandedIndicatorRight, right, right2);
}

/**
 * Updates a soldier's name/rank/tu/energy/health/morale.
 */
void BattlescapeState::updateSoldierInfo(bool checkFOV)
{
	BattleUnit *battleUnit = _save->getSelectedUnit();

	for (int i = 0; i < VISIBLE_MAX; ++i)
	{
		_btnVisibleUnit[i]->setVisible(false);
		_numVisibleUnit[i]->setVisible(false);
		_visibleUnit[i] = 0;
	}

	bool playableUnit = _battleGame->playableUnitSelected();
	_rank->setVisible(playableUnit);
	_rankTiny->setVisible(playableUnit);
	_numTimeUnits->setVisible(playableUnit);
	_barTimeUnits->setVisible(playableUnit);
	_barTimeUnits->setVisible(playableUnit);
	_numEnergy->setVisible(playableUnit);
	_barEnergy->setVisible(playableUnit);
	_barEnergy->setVisible(playableUnit);
	_numHealth->setVisible(playableUnit);
	_barHealth->setVisible(playableUnit);
	_barHealth->setVisible(playableUnit);
	_numMorale->setVisible(playableUnit);
	_barMorale->setVisible(playableUnit);
	_barMorale->setVisible(playableUnit);
	if (_manaBarVisible)
	{
		_barMana->setVisible(playableUnit);
	}
	_btnLeftHandItem->setVisible(playableUnit);
	_btnRightHandItem->setVisible(playableUnit);

	drawHandsItems();

	if (!playableUnit)
	{
		_txtName->setText("");
		resetUiButton();
		toggleKneelButton(0);
		return;
	}

	_txtName->setText(battleUnit->getName(_game->getLanguage(), false));
	Soldier *soldier = battleUnit->getGeoscapeSoldier();
	if (soldier != 0)
	{
		if (soldier->hasCallsign() && !_save->isNameDisplay())
		{
			_txtName->setText(soldier->getCallsign());
		}
		// presence of custom background determines what should happen
		Surface *customBg = _game->getMod()->getSurface("AvatarBackground", false);
		if (customBg == 0)
		{
			// show rank (vanilla behaviour)
			SurfaceSet *texture = _game->getMod()->getSurfaceSet("SMOKE.PCK");
			auto* frame = texture->getFrame(soldier->getRankSpriteBattlescape());
			if (frame)
			{
				frame->blitNShade(_rank, 0, 0);
			}
		}
		else
		{
			// show tiny rank (modded)
			SurfaceSet *texture = _game->getMod()->getSurfaceSet("TinyRanks");
			Surface *spr = texture->getFrame(soldier->getRankSpriteTiny());
			if (spr)
			{
				spr->blitNShade(_rankTiny, 0, 0);
			}

			// use custom background (modded)
			customBg->blitNShade(_rank, 0, 0);

			// show avatar
			Armor *customArmor = soldier->getArmor();
			if (!soldier->getRules()->getArmorForAvatar().empty())
			{
				customArmor = _game->getMod()->getArmor(soldier->getRules()->getArmorForAvatar());
			}
			if (customArmor->hasLayersDefinition())
			{
				std::vector<std::pair<const Surface*, std::string>> hdLayers;
				for (const auto& layer : soldier->getArmorLayers(customArmor))
				{
					Surface* surf = _game->getMod()->getSurface(layer, true);

					SurfaceCrop crop = surf->getCrop();
					crop.getCrop()->x = soldier->getRules()->getAvatarOffsetX();
					crop.getCrop()->y = soldier->getRules()->getAvatarOffsetY();
					crop.getCrop()->w = 26;
					crop.getCrop()->h = 23;

					crop.blit(_rank);
					hdLayers.emplace_back(surf, layer);
				}
				HdUiArt::composeLayerPart(_rank, customBg, hdLayers, soldier->getRules()->getAvatarOffsetX(), soldier->getRules()->getAvatarOffsetY());
			}
			else
			{
				std::string look = soldier->getArmor()->getSpriteInventory();
				if (!soldier->getRules()->getArmorForAvatar().empty())
				{
					look = _game->getMod()->getArmor(soldier->getRules()->getArmorForAvatar())->getSpriteInventory();
				}
				const std::string gender = soldier->getGender() == GENDER_MALE ? "M" : "F";
				std::stringstream ss;
				Surface *surf = 0;

				for (int i = 0; i <= RuleSoldier::LookVariantBits; ++i)
				{
					ss.str("");
					ss << look;
					ss << gender;
					ss << (int)soldier->getLook() + (soldier->getLookVariant() & (RuleSoldier::LookVariantMask >> i)) * 4;
					ss << ".SPK";
					surf = _game->getMod()->getSurface(ss.str(), false);
					if (surf)
					{
						break;
					}
				}
				if (!surf)
				{
					ss.str("");
					ss << look;
					ss << ".SPK";
					surf = _game->getMod()->getSurface(ss.str(), false);
				}
				if (!surf)
				{
					surf = _game->getMod()->getSurface(look, true);
				}

				// crop
				SurfaceCrop crop = surf->getCrop();
				crop.getCrop()->x = soldier->getRules()->getAvatarOffsetX();
				crop.getCrop()->y = soldier->getRules()->getAvatarOffsetY();
				crop.getCrop()->w = 26;
				crop.getCrop()->h = 23;

				crop.blit(_rank);
			}
		}
	}
	else
	{
		_rank->clear();
		_rankTiny->clear();
	}
	_numTimeUnits->setValue(battleUnit->getTimeUnits());
	_barTimeUnits->setMax(battleUnit->getBaseStats()->tu);
	_barTimeUnits->setValue(battleUnit->getTimeUnits());
	_numEnergy->setValue(battleUnit->getEnergy());
	_barEnergy->setMax(battleUnit->getBaseStats()->stamina);
	_barEnergy->setValue(battleUnit->getEnergy());
	_numHealth->setValue(battleUnit->getHealth());
	_barHealth->setMax(battleUnit->getBaseStats()->health);
	_barHealth->setValue(battleUnit->getHealth());
	_barHealth->setValue2(battleUnit->getStunlevel());
	_numMorale->setValue(battleUnit->getMorale());
	_barMorale->setMax(100);
	_barMorale->setValue(battleUnit->getMorale());
	if (_manaBarVisible)
	{
		_barMana->setMax(battleUnit->getBaseStats()->mana);
		_barMana->setValue(battleUnit->getMana());
	}

	toggleKneelButton(battleUnit);

	if (checkFOV)
	{
		_save->getTileEngine()->calculateFOV(_save->getSelectedUnit());
	}

	// go through all units visible to the selected soldier (or other unit, e.g. mind-controlled enemy)
	int j = 0;
	for (auto* bu : *battleUnit->getVisibleUnits())
	{
		if (j >= VISIBLE_MAX) break; // loop finished
		_btnVisibleUnit[j]->setTooltip(_txtVisibleUnitTooltip[j]);
		_btnVisibleUnit[j]->setVisible(true);
		_numVisibleUnit[j]->setVisible(true);
		_visibleUnit[j] = bu;
		++j;
	}

	// remember where red indicators turn green
	_numberOfDirectlyVisibleUnits = j;

	// go through all units on the map
	for (auto* bu : *_save->getUnits())
	{
		if (j >= VISIBLE_MAX) break; // loop finished
		// check if they are hostile and visible (by any friendly unit)
		if (bu->getOriginalFaction() == FACTION_HOSTILE && !bu->isOut() && bu->getVisible())
		{
			bool alreadyShown = false;
			// check if they are not already shown (e.g. because we see them directly)
			for (auto* bu2 : *battleUnit->getVisibleUnits())
			{
				if (bu->getId() == bu2->getId())
				{
					alreadyShown = true;
				}
			}
			if (AiProbe::upstreamVis())
			{
				alreadyShown = AiProbe::upstreamSees(battleUnit, bu, 3); // UPSTREAM_VIS (bench, upstream 613ec4a28)
			}
			if (!alreadyShown)
			{
				_btnVisibleUnit[j]->setTooltip(_txtVisibleUnitTooltip[j]);
				_btnVisibleUnit[j]->setVisible(true);
				_numVisibleUnit[j]->setVisible(true);
				_visibleUnit[j] = bu;
				++j;
			}
		}
	}

	// remember where green indicators turn blue
	_numberOfEnemiesTotal = j;

	{
		// go through all wounded units under player's control (incl. unconscious)
		for (auto* bu : *_save->getUnits())
		{
			if (j >= VISIBLE_MAX) break; // loop finished
			if (bu->getFaction() == FACTION_PLAYER && bu->getStatus() != STATUS_DEAD && !bu->isIgnored() && bu->indicatorsAreEnabled())
			{
				if (bu->getFatalWounds() > 0 || (Options::oxceShowBurningAsWounded && bu->getFire() > 0))
				{
					_btnVisibleUnit[j]->setTooltip(_txtVisibleUnitTooltip[VISIBLE_MAX]);
					_btnVisibleUnit[j]->setVisible(true);
					_numVisibleUnit[j]->setVisible(true);
					_visibleUnit[j] = bu;
					++j;
				}
			}
		}
	}

	// remember where blue indicators turn purple
	_numberOfEnemiesTotalPlusWounded = j;

	{
		// first show all stunned allies with negative health regen (usually caused by high stun level)
		for (auto* bu : *_save->getUnits())
		{
			if (j >= VISIBLE_MAX) break; // loop finished
			if (bu->getOriginalFaction() == FACTION_PLAYER && bu->getStatus() == STATUS_UNCONSCIOUS && bu->hasNegativeHealthRegen() && bu->indicatorsAreEnabled())
			{
				_btnVisibleUnit[j]->setTooltip(_txtVisibleUnitTooltip[VISIBLE_MAX + 1]);
				_btnVisibleUnit[j]->setVisible(true);
				_numVisibleUnit[j]->setVisible(true);
				_visibleUnit[j] = bu;
				++j;
			}
		}

		// then show all standing units under player's control with high stun level
		for (auto* bu : *_save->getUnits())
		{
			if (j >= VISIBLE_MAX) break; // loop finished
			if (bu->getFaction() == FACTION_PLAYER && !(bu->isOut()) && bu->getHealth() > 0 && bu->indicatorsAreEnabled())
			{
				if (bu->getStunlevel() * 100 / bu->getHealth() >= 75)
				{
					_btnVisibleUnit[j]->setTooltip(_txtVisibleUnitTooltip[VISIBLE_MAX+1]);
					_btnVisibleUnit[j]->setVisible(true);
					_numVisibleUnit[j]->setVisible(true);
					_visibleUnit[j] = bu;
					++j;
				}
			}
		}
	}

	updateUiButton(battleUnit);
}

void BattlescapeState::updateUiButton(const BattleUnit *battleUnit)
{
	BattleItem *psiWeapon = battleUnit->getSpecialWeapon(BT_PSIAMP);

	BattleType type = BT_NONE;
	BattleItem *specialWeapon = battleUnit->getSpecialIconWeapon(type); // updates type!
	bool hasSpecialWeapon = specialWeapon && type != BT_NONE && type != BT_AMMO && type != BT_GRENADE && type != BT_PROXIMITYGRENADE && type != BT_FLARE && type != BT_CORPSE;

	// if we have psi amp with icon then it will show one button only, but if we have two psi amps and one with icon is second (this is important) then we will show both buttons.
	bool hasPsiWeapon = psiWeapon != 0 && psiWeapon != specialWeapon;

	bool hasSkills = battleUnit->getGeoscapeSoldier() && battleUnit->skillMenuCheck();

	resetUiButton();

	int offset = 0;
	auto show = [&](BattlescapeButton* btn, int spriteIndex)
	{
		if (offset < SPECIAL_BUTTONS_MAX)
		{
			_game->getMod()->getSurfaceSet("SPICONS.DAT")->getFrame(spriteIndex)->blitNShade(btn, 0, 0);
			btn->setVisible(true);
			btn->setX(_posSpecialActions[offset]);
			++offset;
		}
	};


	if (hasSpecialWeapon)
	{
		show(_btnSpecial, specialWeapon->getRules()->getSpecialIconSprite());
	}
	if (hasSkills)
	{
		show(_btnSkills, battleUnit->getGeoscapeSoldier()->getRules()->getSkillIconSprite());
	}
	if (hasPsiWeapon)
	{
		bool canUsePsiWeapon = (psiWeapon->getRules()->getCostPanic().Time > 0) || (psiWeapon->getRules()->getCostUse().Time > 0);
		if (canUsePsiWeapon)
		{
			show(_btnPsi, 1);
		}
	}
}

void BattlescapeState::resetUiButton()
{
	BattlescapeButton* btns[] = {
		_btnPsi,
		_btnSkills,
		_btnSpecial,
	};

	for (auto* btn : btns)
	{
		btn->setVisible(false);
		btn->setX(_posSpecialActions[0]);
	}
}

/**
 * Shifts the red colors of the visible unit buttons backgrounds.
 */
void BattlescapeState::blinkVisibleUnitButtons()
{
	static int delta = 1, color = 32;

	for (int i = 0; i < VISIBLE_MAX;  ++i)
	{
		if (_btnVisibleUnit[i]->getVisible() == true)
		{
			_btnVisibleUnit[i]->drawRect(0, 0, 15, 12, 15);
			int bgColor = i < _numberOfDirectlyVisibleUnits ? color : i < _numberOfEnemiesTotal ? _indicatorGreen : i < _numberOfEnemiesTotalPlusWounded ? _indicatorBlue : _indicatorPurple;
			// gentle mode: the camera no longer goes to reaction fire, so its shooters stand out instead, steady
			const bool reacted = HdGentle::on() && _map->firedReactionThisTurn(_visibleUnit[i]);
			if (reacted)
			{
				bgColor = HdGentle::REACTION_COLOR;
			}
			_btnVisibleUnit[i]->drawRect(1, 1, 13, 10, bgColor);

			// mirror the same number above the unit itself, but only for directly visible enemies;
			// OXCE-HD: Options::oxceHdEnemyNumber - 0 no number, 1 blinking as the button, 2 steady at the ramp's start
			const bool marked = i < _numberOfDirectlyVisibleUnits && Options::oxceHdEnemyNumber > 0;
			_map->setUnitMarker(i, marked ? _visibleUnit[i] : 0, (Uint8)(Options::oxceHdEnemyNumber == 2 && !reacted ? 32 : bgColor));
		}
		else
		{
			_map->setUnitMarker(i, 0, 0);
		}
	}

	if (color == 44) delta = -2;
	if (color == 32) delta = 1;

	color += delta;
}

/**
 * Shifts the colors of the health bar when unit has fatal wounds.
 */
void BattlescapeState::blinkHealthBar()
{
	static Uint8 color = 0, maxcolor = 3, step = 0;

	step = 1 - step;	// 1, 0, 1, 0, ...
	BattleUnit *bu = _save->getSelectedUnit();
	if (step == 0 || bu == 0 || !_barHealth->getVisible()) return;

	if (++color > maxcolor) color = maxcolor - 3;

	for (int i = 0; i < BODYPART_MAX; i++)
	{
		if (bu->getFatalWound((UnitBodyPart)i) > 0)
		{
			_barHealth->setColor(_barHealthColor + color);
			return;
		}
	}
	if (_barHealth->getColor() != _barHealthColor) // avoid redrawing if we don't have to
		_barHealth->setColor(_barHealthColor);
}

/**
 * Popups a context sensitive list of actions the user can choose from.
 * Some actions result in a change of gamestate.
 * @param item Item the user clicked on (righthand/lefthand)
 * @param middleClick was it a middle click?
 */
void BattlescapeState::handleItemClick(BattleItem *item, bool middleClick)
{
	// make sure there is an item, and the battlescape is in an idle state
	if (item && !_battleGame->isBusy())
	{
		if (middleClick)
		{
			std::string articleId = item->getRules()->getUfopediaType();
			Ufopaedia::openArticle(_game, articleId);
		}
		else
		{
			_battleGame->getCurrentAction()->weapon = item;
			popup(new ActionMenuState(_battleGame->getCurrentAction(), _icons->getX(), _icons->getY() - _panelShift + 16));
			if (item->getRules()->getBattleType() == BT_FIREARM)
			{
				_battleGame->playUnitResponseSound(_battleGame->getCurrentAction()->actor, 2); // "select weapon" sound
			}
		}
	}
}

/**
 * Animates map objects on the map, also smoke,fire, ...
 */
void BattlescapeState::animate()
{
	if (_menuAnim)
	{
		_map->animateDrawOnly();
		return;
	}
	if (AiProbe::fast())
	{
		_map->animate(false); // UFO doors only, nothing on the screen is animated
		return;
	}
	// XP-000097: in the HD drawing modes the picture is redrawn also while a battle state is busy (smoke and fire went still
	// while a unit walked or shot); the classic drawing keeps the game's own rule
	_map->animate(!_battleGame->isBusy() || _map->hdAnimWanted());

	blinkVisibleUnitButtons();
	blinkHealthBar();

	if (!_map->getProjectile())
	{
		drawHandsItems();
	}
}

/**
 * The action menu or the skill menu is open over the battle (XP-000097): only the top state thinks, so the timer of
 * the animation stood still and with it the smoke and the fire. Here it runs for the picture alone: the animation of
 * the map for drawing and a redraw. The game timer, the battle, the ambient sounds and the random numbers are not touched.
 */
void BattlescapeState::animateInMenu()
{
	if (!_map->hdAnimWanted() || !_animTimer->isRunning())
	{
		return;
	}
	_menuAnim = true;
	_animTimer->think(this, 0);
	_menuAnim = false;
}

/**
 * Handles the battle game state.
 */
void BattlescapeState::handleState()
{
	_battleGame->handleState();
}

/**
 * Sets the timer interval for think() calls of the state.
 * @param interval An interval in ms.
 */
void BattlescapeState::setStateInterval(Uint32 interval)
{
	_gameTimer->setInterval(interval);
}

/**
 * Gets pointer to the game. Some states need this info.
 * @return Pointer to game.
 */
Game *BattlescapeState::getGame()
{
	return _game;
}

/**
 * Gets pointer to the map. Some states need this info.
 * @return Pointer to map.
 */
Map *BattlescapeState::getMap() const
{
	return _map;
}

/**
 * Shows a debug message in the topleft corner.
 * @param message Debug message.
 */
void BattlescapeState::debug(const std::string &message)
{
	if (_save->getDebugMode())
	{
		_txtDebug->setText(message);
	}
}

/**
* Shows a bug hunt message in the topleft corner.
*/
void BattlescapeState::bugHuntMessage()
{
	if (_save->getBughuntMode())
	{
		_txtDebug->setText(tr("STR_BUG_HUNT_ACTIVATED"));
	}
}

/**
 * Shows a warning message.
 * @param message Warning message.
 */
void BattlescapeState::warning(const std::string &message)
{
	_warning->showMessage(tr(message));
}

/**
 * Shows a warning message without automatic translation.
 * @param message Warning message.
 */
void BattlescapeState::warningRaw(const std::string &message)
{
	_warning->showMessage(message);
}

/**
 * Shows a warning message without automatic translation.
 * @param message Warning message.
 */
void BattlescapeState::warningLongRaw(const std::string &message)
{
	_warning->showMessage(message, 8);
}

/**
 * Gets melee damage preview.
 * @param actor Selected unit.
 * @param weapon Weapon to use for calculation.
 */
std::string BattlescapeState::getMeleeDamagePreview(BattleUnit *actor, BattleItem *weapon) const
{
	if (!weapon)
		return "";

	bool discovered = false;
	if (_game->getSavedGame()->getMonthsPassed() == -1)
	{
		discovered = true; // new battle mode
	}
	else
	{
		ArticleDefinition *article = _game->getMod()->getUfopaediaArticle(weapon->getRules()->getType(), false);
		if (article && Ufopaedia::isArticleAvailable(_game->getSavedGame(), article))
		{
			discovered = true; // pedia article unlocked
		}
	}

	std::ostringstream ss;
	if (discovered)
	{
		int totalDamage = 0;
		const RuleDamageType *dmgType;
		BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(BA_HIT, actor, weapon);
		if (weapon->getRules()->getBattleType() == BT_MELEE)
		{
			totalDamage += weapon->getRules()->getPowerBonus(attack);
			dmgType = weapon->getRules()->getDamageType();
		}
		else
		{
			totalDamage += weapon->getRules()->getMeleeBonus(attack);
			dmgType = weapon->getRules()->getMeleeType();
		}

		ss << tr(weapon->getRules()->getType());
		ss << "\n";
		ss << dmgType->getRandomDamage(totalDamage, 1);
		ss << "-";
		ss << dmgType->getRandomDamage(totalDamage, 2);
		if (dmgType->RandomType == DRT_UFO_WITH_TWO_DICE)
			ss << "*";
	}
	else
	{
		ss << tr(weapon->getRules()->getType());
		ss << "\n?-?";
	}

	return ss.str();
}

/**
 * Takes care of any events from the core game engine.
 * @param action Pointer to an action.
 */
inline void BattlescapeState::handle(Action *action)
{
	// HD render: a key or a click (not the wheel) cuts the final blow short (HdKillCam)
	const SDL_Event *ev = action->getDetails();
	if ((ev->type == SDL_KEYDOWN || (ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button != SDL_BUTTON_WHEELUP && ev->button.button != SDL_BUTTON_WHEELDOWN))
		&& HdKillCam::running())
	{
		HdKillCam::skip();
	}
	if (!_firstInit)
	{
		if (_game->getCursor()->getVisible() || ((action->getDetails()->type == SDL_MOUSEBUTTONDOWN || action->getDetails()->type == SDL_MOUSEBUTTONUP) && _game->isRightClick(action)))
		{
			State::handle(action);

			if (Options::touchEnabled == false && _isMouseScrolling && !Options::battleDragScrollInvert)
			{
				_map->setSelectorPosition((int)((_cursorPosition.x - _game->getScreen()->getCursorLeftBlackBand()) / action->getXScale()) * _map->getScale(), (int)((_cursorPosition.y - _game->getScreen()->getCursorTopBlackBand()) / action->getYScale()) * _map->getScale());
			}

			if (Options::oxceThumbButtons && action->getDetails()->type == SDL_MOUSEBUTTONDOWN)
			{
				if (action->getDetails()->button.button == SDL_BUTTON_X1)
				{
					btnNextSoldierClick(action);
				}
				else if (action->getDetails()->button.button == SDL_BUTTON_X2)
				{
					btnPrevSoldierClick(action);
				}
			}

			if (action->getDetails()->type == SDL_KEYDOWN)
			{
				SDLKey key = action->getDetails()->key.keysym.sym;
				bool ctrlPressed = _game->isCtrlPressed();
				bool shiftPressed = _game->isShiftPressed();
				bool altPressed = _game->isAltPressed();

				// "shift-hotkey" - select without centering
				if (shiftPressed)
				{
					if (key == Options::keyBattleNextUnit)
					{
						btnNextSoldierClick(action);
					}
					else if (key == Options::keyBattlePrevUnit)
					{
						btnPrevSoldierClick(action);
					}
				}

				// "ctrl-b" - reopen briefing
				if (key == SDLK_b && ctrlPressed)
				{
					Craft* ycraft = nullptr;
					for (auto* xbase : *_game->getSavedGame()->getBases())
					{
						for (auto* xcraft : *xbase->getCrafts())
						{
							if (xcraft->isInBattlescape())
							{
								ycraft = xcraft;
								break;
							}
						}
						if (ycraft) break;
					}

					_game->pushState(new BriefingState(ycraft, 0, true));
				}
				// "ctrl-c" - camera: toggle show single map level
				else if (key == SDLK_c && ctrlPressed)
				{
					_map->getCamera()->toggleShowSingleLayer();

					if (_map->getCamera()->getShowSingleLayer())
						warningLongRaw(tr("STR_SINGLE_MAP_LAYER_ACTIVATED"));
					else
						warning("STR_SINGLE_MAP_LAYER_DEACTIVATED");
				}
				// "ctrl-f" - show fatal wounds
				else if (key == SDLK_f && ctrlPressed)
				{
					if (_save->getSide() == FACTION_PLAYER)
					{
						auto* bu = _save->getSelectedUnit();
						if (bu)
						{
							std::ostringstream ss;
							ss << tr("STR_FATAL_WOUNDS");
							ss << "\n";
							for (int i = 0; i < BODYPART_MAX; ++i)
							{
								if (bu->getFatalWound((UnitBodyPart)i))
								{
									ss << "\n";
									ss << _game->getLanguage()->getString(PARTS_STRING[i]);
								}
							}
							_game->pushState(new InfoboxState(ss.str()));
						}
					}
				}
				// "ctrl-h" - show hit log
				else if (key == SDLK_h && ctrlPressed)
				{
					if (_save->getSide() == FACTION_PLAYER)
					{
						if (Options::oxceDisableHitLog)
						{
							_game->pushState(new InfoboxState(tr("STR_THIS_FEATURE_IS_DISABLED_4")));
						}
						else if (altPressed)
						{
							// turn diary
							_game->pushState(new TurnDiaryState(_save->getHitLog()));
						}
						else
						{
							// hit log
							std::string hitLogText = _save->getHitLog()->getHitLogText();
							if (!hitLogText.empty())
								_game->pushState(new InfoboxState(hitLogText));
						}
					}
				}
				// "ctrl-Home" - reset default palettes
				else if (key == SDLK_HOME && ctrlPressed)
				{
					_paletteResetRequested = true;
					init();
				}
				// "ctrl-End" - toggle between various debug vision/brightness modes
				else if (key == SDLK_END && ctrlPressed)
				{
					_map->toggleDebugVisionMode();
				}
				// "ctrl-shift-Del" - clear TUs for all allied units
				else if (key == SDLK_DELETE && ctrlPressed && shiftPressed)
				{
					if (_save->getSide() == FACTION_PLAYER)
					{
						for (auto* bu : *_save->getUnits())
						{
							if (bu->getFaction() == _save->getSide() && !bu->isOut())
							{
								bu->clearTimeUnits();
							}
						}
						updateSoldierInfo();
					}
				}
				// "ctrl-s" - switch xcom unit speed to max and back
				else if (key == SDLK_s && ctrlPressed)
				{
					if (HdGentle::on())
					{
						// the gentle mode holds the unit speed (HdGentle::xcomSpeed): say so rather than claim a switch
						warning("STR_GENTLE_QUICK_MODE_LOCKED");
					}
					else if (_save->getSide() == FACTION_PLAYER)
					{
						if (Options::battleXcomSpeedOrig >= 1 && Options::battleXcomSpeedOrig <= 40)
						{
							Options::battleXcomSpeed = Options::battleXcomSpeedOrig;
							Options::battleXcomSpeedOrig = -1;
							warning("STR_QUICK_MODE_DEACTIVATED");
						}
						else
						{
							Options::battleXcomSpeedOrig = Options::battleXcomSpeed;
							Options::battleXcomSpeed = 1;
							warningLongRaw(tr("STR_QUICK_MODE_ACTIVATED"));
						}
					}
					else
					{
						if (Options::battleAlienSpeedOrig >= 1 && Options::battleAlienSpeedOrig <= 40)
						{
							Options::battleAlienSpeed = Options::battleAlienSpeedOrig;
							Options::battleAlienSpeedOrig = -1;
							warning("STR_QUICK_MODE_DEACTIVATED");
						}
						else
						{
							Options::battleAlienSpeedOrig = Options::battleAlienSpeed;
							Options::battleAlienSpeed = 1;
							warning("STR_QUICK_MODE_ACTIVATED");
						}
					}
				}
				// "ctrl-x" - mute/unmute unit response sounds
				else if (key == SDLK_x && ctrlPressed)
				{
					if (_game->getMod()->getEnableUnitResponseSounds())
					{
						Options::oxceEnableUnitResponseSounds = !Options::oxceEnableUnitResponseSounds;
					}
				}
				// "ctrl-e" - experience log
				else if (key == SDLK_e && ctrlPressed)
				{
					if (altPressed)
					{
						_game->pushState(new NoExperienceState());
					}
					else if (shiftPressed)
					{
						_game->pushState(new ExperienceOverviewState(this));
					}
					else
					{
						std::ostringstream ss;
						ss << tr("STR_NO_EXPERIENCE_YET");
						ss << "\n\n";
						bool first = true;
						for (auto* bu : *_save->getUnits())
						{
							if (bu->getOriginalFaction() == FACTION_PLAYER && !bu->isOut())
							{
								if (bu->getGeoscapeSoldier() && !bu->hasGainedAnyExperience())
								{
									if (!first) ss << ", ";
									if (bu == _save->getSelectedUnit())
										ss << Unicode::TOK_COLOR_FLIP << bu->getName(_game->getLanguage()) << Unicode::TOK_COLOR_FLIP;
									else
										ss << bu->getName(_game->getLanguage());
									first = false;
								}
							}
						}
						_game->pushState(new InfoboxState(ss.str()));
					}
				}
				// "alt-c" - custom marker
				else if (key == SDLK_c && altPressed)
				{
					BattleUnit* unitUnderTheCursor = nullptr;
					{
						Position newPos;
						_map->getSelectorPosition(&newPos);
						Tile* tile = _save->getTile(newPos);
						if (tile)
						{
							unitUnderTheCursor = tile->getOverlappingUnit(_save);
						}
					}
					// mark a friendly unit under the cursor
					if (unitUnderTheCursor && unitUnderTheCursor->getFaction() == FACTION_PLAYER && !unitUnderTheCursor->isOut())
					{
						unitUnderTheCursor->setCustomMarker((unitUnderTheCursor->getCustomMarker() + 1) % 5); // rotate 4 colors + turned off
					}
				}
				// "ctrl-m" - melee damage preview
				else if (key == SDLK_m && ctrlPressed)
				{
					BattleUnit *actor = _save->getSelectedUnit();
					if (actor)
					{
						BattleItem *leftWeapon = actor->getLeftHandWeapon();

						BattleItem *rightWeapon = actor->getRightHandWeapon();

						BattleItem *specialWeapon = 0;
						auto typesToCheck = {BT_MELEE, BT_PSIAMP, BT_FIREARM, BT_MEDIKIT, BT_SCANNER, BT_MINDPROBE};
						for (auto& type : typesToCheck)
						{
							specialWeapon = actor->getSpecialWeapon(type);
							if (specialWeapon && specialWeapon->getRules()->isSpecialUsingEmptyHand())
							{
								break;
							}
							specialWeapon = 0;
						}

						BattleType type;
						BattleItem *anotherSpecialWeapon = actor->getSpecialIconWeapon(type);
						if (anotherSpecialWeapon && anotherSpecialWeapon == specialWeapon)
						{
							anotherSpecialWeapon = 0;
						}

						std::ostringstream ss;
						bool first = true;
						if (leftWeapon)
						{
							ss << getMeleeDamagePreview(actor, leftWeapon);
							first = false;
						}
						if (rightWeapon)
						{
							if (!first) ss << "\n\n";
							ss << getMeleeDamagePreview(actor, rightWeapon);
							first = false;
						}
						if (specialWeapon)
						{
							if (!first) ss << "\n\n";
							ss << getMeleeDamagePreview(actor, specialWeapon);
							first = false;
						}
						if (anotherSpecialWeapon)
						{
							if (!first) ss << "\n\n";
							ss << getMeleeDamagePreview(actor, anotherSpecialWeapon);
							first = false;
						}

						_game->pushState(new InfoboxState(ss.str()));
					}
				}
				// "ctrl-w" - warp unit
				else if ((_save->getDebugMode() || _save->isPreview()) && key == SDLK_w && ctrlPressed)
				{
					BattleUnit *unit = _save->getSelectedUnit();
					if (unit)
					{
						Position newPos;
						_map->getSelectorPosition(&newPos);
						if (_save->getTileEngine()->isPositionValidForUnit(newPos, unit))
						{
							debug("Beam me up Scotty");
							_save->getPathfinding()->removePreview();

							unit->setTile(_save->getTile(newPos), _save);
							unit->setPosition(newPos);

							//free refresh as bonus
							unit->updateUnitStats(true, false);
							_save->getTileEngine()->calculateLighting(LL_UNITS);
							_battleGame->handleState();
							updateSoldierInfo(true);
						}
					}
				}
				if (Options::debug)
				{
					// "ctrl-d" - enable debug mode
					if (key == SDLK_d && ctrlPressed)
					{
						_save->setDebugMode();
						debug("Debug Mode");
					}
					// "ctrl-v" - reset tile visibility
					else if (_save->getDebugMode() && key == SDLK_v && ctrlPressed)
					{
						debug("Resetting tile visibility");
						_save->resetTiles();
					}
					else if (_save->getDebugMode() && (key == SDLK_k || key == SDLK_j) && ctrlPressed)
					{
						bool stunOnly = (key == SDLK_j);
						BattleUnit *unitUnderTheCursor = nullptr;
						if (shiftPressed || altPressed)
						{
							Position newPos;
							_map->getSelectorPosition(&newPos);
							Tile *tile = _save->getTile(newPos);
							if (tile)
							{
								unitUnderTheCursor = tile->getOverlappingUnit(_save);
							}
						}
						if (shiftPressed)
						{
							// kill (ctrl-shift-k) or stun (ctrl-shift-j) just a single unit (under the cursor)
							if (unitUnderTheCursor && !unitUnderTheCursor->isOut())
							{
								debug("Bingo!");
								unitUnderTheCursor->damage(Position(0, 0, 0), 1000, _game->getMod()->getDamageType(stunOnly ? DT_STUN : DT_MELEE), _save, {});
							}
						}
						else
						{
							if (stunOnly)
							{
								// "ctrl-j" - stun all aliens
								debug("Deploying Celine Dion album");
							}
							else
							{
								// "ctrl-k" - kill all aliens
								debug("Influenza bacterium dispersed");
							}
							for (auto* bu : *_save->getUnits())
							{
								if (unitUnderTheCursor && unitUnderTheCursor == bu)
								{
									// kill (ctrl-alt-k) or stun (ctrl-alt-j) all aliens EXCEPT the one under the cursor
									continue;
								}
								if (bu->getOriginalFaction() == FACTION_HOSTILE && !bu->isOut())
								{
									bu->damage(Position(0, 0, 0), 1000, _game->getMod()->getDamageType(stunOnly ? DT_STUN : DT_MELEE), _save, { });
								}
							}
						}
						// headless checks of the final blow (OXCE_HD_DUMP_KILLCAM): the debug kill counts as a blow, so the fall plays
						const bool asBlow = !stunOnly && getenv("OXCE_HD_DUMP_KILLCAM");
						_battleGame->checkForCasualties(asBlow ? _game->getMod()->getDamageType(DT_MELEE) : nullptr, BattleActionAttack{}, !asBlow, false);
						_battleGame->handleState();
					}
					else if (_save->getDebugMode() && (key == SDLK_m || key == SDLK_p) && ctrlPressed && shiftPressed)
					{
						BattleUnit* unitUnderTheCursor = nullptr;
						{
							Position newPos;
							_map->getSelectorPosition(&newPos);
							Tile* tile = _save->getTile(newPos);
							if (tile)
							{
								unitUnderTheCursor = tile->getOverlappingUnit(_save);
							}
						}
						// mind control (ctrl-shift-m) or panic (ctrl-shift-p) just a single unit (under the cursor)
						if (unitUnderTheCursor && !unitUnderTheCursor->isOut())
						{
							if (key == SDLK_p)
							{
								int moraleLoss = unitUnderTheCursor->reduceByBravery(100);
								if (moraleLoss > 0)
								{
									debug("Have you paid your taxes yet?");
									unitUnderTheCursor->moraleChange(-moraleLoss);
									_game->pushState(new InfoboxState(_game->getLanguage()->getString("STR_MORALE_ATTACK_SUCCESSFUL")));
								}
							}
							else
							{
								if (unitUnderTheCursor->getFaction() != FACTION_PLAYER)
								{
									debug("My mind to your mind, my thoughts to your thoughts.");
									unitUnderTheCursor->convertToFaction(FACTION_PLAYER);
									//unitUnderTheCursor->recoverTimeUnits();
									unitUnderTheCursor->allowReselect();
									unitUnderTheCursor->abortTurn(); // resets unit status to STANDING
									_game->pushState(new InfoboxState(_game->getLanguage()->getString("STR_MIND_CONTROL_SUCCESSFUL")));
								}
							}
						}
					}
					// f11 - voxel map dump
					else if (key == SDLK_F11)
					{
						saveVoxelMap();
					}
					// f9 - ai
					else if (key == SDLK_F9 && Options::traceAI)
					{
						saveAIMap();
					}
				}
				// Lua mods: reload from disk, and with no Lua in the game this stays a quick save
				if (key == SDLK_F5 && _game->isCtrlPressed() && _game->getMod()->getLuaHost())
				{
					warningRaw(_game->getMod()->getLuaHost()->reload());
					return;
				}
				// the player's way to the screens of Lua mods
				if (key == Options::keyLuaMods && _game->getMod()->getLuaHost() && _game->getMod()->getLuaHost()->hasMenuScreens())
				{
					_game->pushState(new LuaModsState());
					return;
				}
				// quick save and quick load
				if (!_game->getSavedGame()->isIronman() && !Options::oxceNoBattleSaves && !_save->isPreview())
				{
					if (key == Options::keyQuickSave)
					{
						_game->pushState(new SaveGameState(OPT_BATTLESCAPE, SAVE_QUICK, _palette));
					}
					else if (key == Options::keyInstaSave)
					{
						_game->pushState(new SaveGameState(OPT_BATTLESCAPE, SAVE_INSTA, _palette));
					}
					else if (key == Options::keyQuickLoad)
					{
						_game->pushState(new LoadGameState(OPT_BATTLESCAPE, SAVE_QUICK, _palette));
					}
				}

				// voxel view dump
				if (key == Options::keyBattleVoxelView)
				{
					saveVoxelView();
				}

				// HD render test dump (deterministic frame capture); the bare key is the feedback form
				if (key == Options::keyBattleHdTestDump && _game->isCtrlPressed())
				{
					hdTestDump();
				}
				// HD render: cycle how the canvas draws sprites (nearest / HD packs / HD packs + smoothing);
				// never on a key that already loads the quick save or dumps the voxel map
				if (key == Options::keyBattleHdModeToggle && key != Options::keyQuickLoad && !(Options::debug && key == SDLK_F11))
				{
					hdModeToggle();
				}
				// HD lab (Engine/HdLab.h): [ and ] turn the battle map by a quarter, once the lab is open
				if ((key == SDLK_LEFTBRACKET || key == SDLK_RIGHTBRACKET) && HdLab::unlocked())
				{
					Options::oxceHdMapRotation = ((Options::oxceHdMapRotation + (key == SDLK_RIGHTBRACKET ? 1 : 3)) % 4 + 4) % 4;
					_map->getCamera()->setRotation(HdLab::mapRotation());
					_map->refreshSelectorPosition();
					_map->invalidate();
				}
			}
		}
	}
}

/**
 * Saves a map as used by the AI.
 */
void BattlescapeState::saveAIMap()
{
	Uint32 start = SDL_GetTicks();
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit) return;

	int w = _save->getMapSizeX();
	int h = _save->getMapSizeY();

	SDL_Surface *img = SDL_AllocSurface(0, w * 8, h * 8, 24, 0xff, 0xff00, 0xff0000, 0);
	Log(LOG_INFO) << "unit = " << unit->getId();
	memset(img->pixels, 0, img->pitch * img->h);

	Position tilePos(unit->getPosition());
	SDL_Rect r;
	r.h = 8;
	r.w = 8;

	for (int y = 0; y < h; ++y)
	{
		tilePos.y = y;
		for (int x = 0; x < w; ++x)
		{
			tilePos.x = x;
			Tile *t = _save->getTile(tilePos);

			if (!t) continue;
			if (!t->isDiscovered(O_FLOOR)) continue;

		}
	}

	for (int y = 0; y < h; ++y)
	{
		tilePos.y = y;
		for (int x = 0; x < w; ++x)
		{
			tilePos.x = x;
			Tile *t = _save->getTile(tilePos);

			if (!t) continue;
			if (!t->isDiscovered(O_FLOOR)) continue;

			r.x = x * r.w;
			r.y = y * r.h;

			if (t->getTUCost(O_FLOOR, MT_FLY) != Pathfinding::INVALID_MOVE_COST && t->getTUCost(O_OBJECT, MT_FLY) != Pathfinding::INVALID_MOVE_COST)
			{
				SDL_FillRect(img, &r, SDL_MapRGB(img->format, 255, 0, 0x20));
				characterRGBA(img, r.x, r.y,'*' , 0x7f, 0x7f, 0x7f, 0x7f);
			} else
			{
				if (!t->getUnit()) SDL_FillRect(img, &r, SDL_MapRGB(img->format, 0x50, 0x50, 0x50)); // gray for blocked tile
			}

			for (int z = tilePos.z; z >= 0; --z)
			{
				Position pos(tilePos.x, tilePos.y, z);
				t = _save->getTile(pos);
				BattleUnit *wat = t->getUnit();
				if (wat)
				{
					switch(wat->getFaction())
					{
					case FACTION_HOSTILE:
						// #4080C0 is Volutar Blue
						characterRGBA(img, r.x, r.y, (tilePos.z - z) ? 'a' : 'A', 0x40, 0x80, 0xC0, 0xff);
						break;
					case FACTION_PLAYER:
						characterRGBA(img, r.x, r.y, (tilePos.z - z) ? 'x' : 'X', 255, 255, 127, 0xff);
						break;
					case FACTION_NEUTRAL:
						characterRGBA(img, r.x, r.y, (tilePos.z - z) ? 'c' : 'C', 255, 127, 127, 0xff);
						break;
					case FACTION_NONE:
					case FACTION_MAX:
						break;
					}
					break;
				}
				pos.z--;
				if (z > 0 && !t->hasNoFloor(_save)) break; // no seeing through floors
			}

			if (t->getMapData(O_NORTHWALL) && t->getMapData(O_NORTHWALL)->getTUCost(MT_FLY) == Pathfinding::INVALID_MOVE_COST)
			{
				lineRGBA(img, r.x, r.y, r.x+r.w, r.y, 0x50, 0x50, 0x50, 255);
			}

			if (t->getMapData(O_WESTWALL) && t->getMapData(O_WESTWALL)->getTUCost(MT_FLY) == Pathfinding::INVALID_MOVE_COST)
			{
				lineRGBA(img, r.x, r.y, r.x, r.y+r.h, 0x50, 0x50, 0x50, 255);
			}
		}
	}

	std::ostringstream ss;

	ss.str("");
	ss << "z = " << tilePos.z;
	stringRGBA(img, 12, 12, ss.str().c_str(), 0, 0, 0, 0x7f);

	int i = 0;
	do
	{
		ss.str("");
		ss << Options::getMasterUserFolder() << "AIExposure" << std::setfill('0') << std::setw(3) << i << ".png";
		i++;
	}
	while (CrossPlatform::fileExists(ss.str()));

	std::vector<unsigned char> out;
	unsigned error = lodepng::encode(out, (const unsigned char*)img->pixels, img->w, img->h, LCT_RGB);
	if (error)
	{
		Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
	}

	SDL_FreeSurface(img);

	CrossPlatform::writeFile(ss.str(), out);
	Log(LOG_INFO) << "saveAIMap() completed in " << SDL_GetTicks() - start << "ms.";
}

/**
 * HD render test: deterministic capture of the current battlescape frame.
 * Writes three files into the user folder:
 *   hdtestNNN_map.png   - the map surface (no UI), base resolution, before any scaling
 *   hdtestNNN_frame.png - the whole base-resolution frame (UI included, no cursor)
 *   hdtestNNN.json      - the state that produced them (camera, resolution, scale, mods)
 * Animation is frozen at phase 0 for that frame and the 3D cursor is hidden, so two
 * dumps of the same save with the same camera must be byte-identical.
 */
/**
 * HD render: cycles the sprite drawing mode of the true-color canvas and shows which one is on.
 */
void BattlescapeState::hdModeToggle()
{
	if (std::string(_map->getCanvasName()) != "Canvas32")
	{
		warningRaw("HD: classic 8-bit canvas, no HD modes (needs a 32-bit display: OpenGL or a scaler)");
		return;
	}
	const int mode = (_map->getHdMode() + 1) % HD_MODE_COUNT;
	Options::oxceHdMode = mode;
	_map->setHdMode(mode);
	syncHdPaletteShift(_game, _save, _paletteResetNeeded);
	static const char *names[HD_MODE_COUNT] = { "HD mode 0: nearest (classic pixels)", "HD mode 1: HD packs, nearest for the rest", "HD mode 2: HD packs + xBRZ smoothing" };
	warningRaw(names[mode]);
}

void BattlescapeState::hdTestDump()
{
	const std::string prefix = HdTest::nextDumpPrefix();
	Screen *screen = _game->getScreen();
	Camera *camera = _map->getCamera();

	_map->hdTestFreeze(prefix + "_map.png");
	screen->requestHdTestDump(prefix + "_frame.png");

	std::vector<std::pair<std::string, std::string> > f;
	auto num = [](long long v) { return std::to_string(v); };
	auto boolean = [](bool v) { return std::string(v ? "true" : "false"); };

	f.emplace_back("format", num(1));
	f.emplace_back("version", HdTest::jsonString(std::string(OPENXCOM_VERSION_SHORT) + OPENXCOM_VERSION_GIT));
	f.emplace_back("master", HdTest::jsonString(Options::getActiveMaster()));
	{
		std::string mods = "[";
		bool first = true;
		for (const auto& pair : Options::mods)
		{
			if (!pair.second) continue;
			if (!first) mods += ", ";
			mods += HdTest::jsonString(pair.first);
			first = false;
		}
		mods += "]";
		f.emplace_back("mods", mods);
	}
	f.emplace_back("save", HdTest::jsonString(_game->getSavedGame()->getName()));
	f.emplace_back("baseWidth", num(screen->getBaseWidth()));
	f.emplace_back("baseHeight", num(screen->getBaseHeight()));
	f.emplace_back("bufferBpp", num(screen->getBpp()));
	f.emplace_back("layered", boolean(screen->isLayered()));
	f.emplace_back("worldScale", num(screen->getWorldScale()));
	f.emplace_back("canvas", HdTest::jsonString(_map->getCanvasName()));
	f.emplace_back("hdMode", num(_map->getHdMode()));
	f.emplace_back("mapRotation", num(camera->getRotation()));
	f.emplace_back("hdUi", num(HdUi::active() ? Options::oxceHdUi : 0));
	f.emplace_back("hdThreads", num(HdWorkers::instance().threads()));
	f.emplace_back("drawMs", num((long long)(_map->getLastDrawMs() * 100)) + "e-2");
	f.emplace_back("flipMs", num((long long)(screen->getLastFlipMs() * 100)) + "e-2");
	f.emplace_back("uiMs", num((long long)(HdUi::instance().lastFrameMs() * 100)) + "e-2");
	f.emplace_back("displayWidth", num(Options::displayWidth));
	f.emplace_back("displayHeight", num(Options::displayHeight));
	f.emplace_back("battlescapeScale", num(Options::battlescapeScale));
	f.emplace_back("useOpenGL", boolean(Options::useOpenGL));
	f.emplace_back("useOpenGLShader", HdTest::jsonString(Options::useOpenGLShader));
	f.emplace_back("useXBRZFilter", boolean(Options::useXBRZFilter));
	f.emplace_back("useHQXFilter", boolean(Options::useHQXFilter));
	f.emplace_back("useScaleFilter", boolean(Options::useScaleFilter));
	f.emplace_back("spriteWidth", num(_map->getSpriteWidth()));
	f.emplace_back("spriteHeight", num(_map->getSpriteHeight()));
	f.emplace_back("k", num(_map->getSpriteWidth() / 32));
	f.emplace_back("mapWidth", num(_save->getMapSizeX()));
	f.emplace_back("mapHeight", num(_save->getMapSizeY()));
	f.emplace_back("mapDepth", num(_save->getMapSizeZ()));
	f.emplace_back("iconHeight", num(_map->getIconHeight()));
	f.emplace_back("iconWidth", num(_map->getIconWidth()));
	f.emplace_back("mapSurfaceWidth", num(_map->getWidth()));
	f.emplace_back("mapSurfaceHeight", num(_map->getHeight()));
	f.emplace_back("viewZoom", num(_map->getViewZoomPercent()));
	{
		Position off = camera->getMapOffset();
		Position center = camera->getCenterPosition();
		f.emplace_back("cameraOffsetX", num(off.x));
		f.emplace_back("cameraOffsetY", num(off.y));
		f.emplace_back("cameraOffsetZ", num(off.z));
		f.emplace_back("cameraCenterX", num(center.x));
		f.emplace_back("cameraCenterY", num(center.y));
		f.emplace_back("cameraCenterZ", num(center.z));
		f.emplace_back("viewLevel", num(camera->getViewLevel()));
		f.emplace_back("showAllLayers", boolean(camera->getShowAllLayers()));
	}
	f.emplace_back("animFrame", num(_save->getAnimFrame()));
	f.emplace_back("turn", num(_save->getTurn()));
	f.emplace_back("side", num((int)_save->getSide()));
	f.emplace_back("globalShade", num(_save->getGlobalShade()));
	f.emplace_back("nightVision", boolean(_map->isNightVisionOn()));
	f.emplace_back("debugVisionMode", num(_map->getDebugVisionMode()));
	f.emplace_back("fadeShade", num(_map->getFadeShade()));
	f.emplace_back("debugMode", boolean(_save->getDebugMode()));

	HdTest::writeJson(prefix + ".json", f);
	Log(LOG_INFO) << "HdTest: dump requested as " << prefix;
}

/**
 * Saves a first-person voxel view of the battlescape.
 */
void BattlescapeState::saveVoxelView()
{
	static const unsigned char pal[30]=
	//			ground		west wall	north wall		object		enemy unit						xcom unit	neutral unit
	{0,0,0, 224,224,224,  192,224,255,  255,224,192, 128,255,128, 192,0,255,  0,0,0, 255,255,255,  224,192,0,  255,64,128 };

	BattleUnit * bu = _save->getSelectedUnit();
	if (bu==0) return; //no unit selected
	std::vector<Position> _trajectory;

	double ang_x, ang_y;
	bool black;
	Tile *tile = 0;
	std::ostringstream ss;
	std::vector<unsigned char> image;
	int test;
	Position originVoxel = _save->getTileEngine()->getSightOriginVoxel(bu);

	Position targetVoxel,hitPos;
	double dist = 0;
	bool _debug = _save->getDebugMode();
	double dir = ((double)bu->getDirection()+4)/4*M_PI;
	image.clear();
	for (int y = -256+32; y < 256+32; ++y)
	{
		ang_y = (((double)y) / 640 * M_PI + M_PI / 2);
		for (int x = -256; x < 256; ++x)
		{
			if (Options::oxceFirstPersonViewFisheyeProjection)
			{
				ang_x = ((double)x / 1024) * M_PI + dir;
				targetVoxel.x = originVoxel.x + (int)(-sin(ang_x) * 1024 * sin(ang_y));
				targetVoxel.y = originVoxel.y + (int)(cos(ang_x) * 1024 * sin(ang_y));
				targetVoxel.z = originVoxel.z + (int)(cos(ang_y) * 1024);
			}
			else
			{
				targetVoxel.x = originVoxel.x + (int)(-sin(dir + M_PI_2) * (x * 4) + cos(dir + M_PI_2) * (1024 + 512));
				targetVoxel.y = originVoxel.y + (int)(cos(dir + M_PI_2) * (x * 4) + sin(dir + M_PI_2) * (1024 + 512));
				targetVoxel.z = originVoxel.z + -y * 4;
			}

			_trajectory.clear();
			test = _save->getTileEngine()->calculateLineVoxel(originVoxel, targetVoxel, false, &_trajectory, bu, nullptr, !_debug) +1;
			black = true;
			if (test!=0 && test!=6)
			{
				tile = _save->getTile(_trajectory.at(0).toTile());
				if (_debug
					|| (tile->isDiscovered(O_WESTWALL) && test == 2)
					|| (tile->isDiscovered(O_NORTHWALL) && test == 3)
					|| (tile->isDiscovered(O_FLOOR) && (test == 1 || test == 4))
					|| test==5
					)
				{
					if (test==5)
					{
						if (tile->getUnit())
						{
							if (tile->getUnit()->getFaction()==FACTION_NEUTRAL) test=9;
							else
							if (tile->getUnit()->getFaction()==FACTION_PLAYER) test=8;
						}
						else
						{
							tile = _save->getBelowTile(tile);
							if (tile && tile->getUnit())
							{
								if (tile->getUnit()->getFaction()==FACTION_NEUTRAL) test=9;
								else
								if (tile->getUnit()->getFaction()==FACTION_PLAYER) test=8;
							}
						}
					}
					hitPos =_trajectory.at(0);
					dist = Position::distance(hitPos, originVoxel);
					black = false;
				}
			}

			if (black)
			{
				dist = 0;
			}
			else
			{
				if (dist>1000) dist=1000;
				if (dist<1) dist=1;
				dist=(1000-(log(dist))*140)/700;//140

				if (hitPos.x%16==15)
				{
					dist*=0.9;
				}
				if (hitPos.y%16==15)
				{
					dist*=0.9;
				}
				if (hitPos.z%24==23)
				{
					dist*=0.9;
				}
				if (dist > 1) dist = 1;
				if (tile) dist *= (16 - (double)tile->getShade())/16;
			}

			image.push_back((int)((double)(pal[test*3+0])*dist));
			image.push_back((int)((double)(pal[test*3+1])*dist));
			image.push_back((int)((double)(pal[test*3+2])*dist));
		}
	}

	int i = 0;
	do
	{
		ss.str("");
		ss << Options::getMasterUserFolder() << "fpslook" << std::setfill('0') << std::setw(3) << i << ".png";
		i++;
	}
	while (CrossPlatform::fileExists(ss.str()));

	std::vector<unsigned char> out;
	unsigned error = lodepng::encode(out, image, 512, 512, LCT_RGB);
	if (error)
	{
		Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
	}
	CrossPlatform::writeFile(ss.str(), out);
	return;
}

/**
 * Saves each layer of voxels on the bettlescape as a png.
 */
void BattlescapeState::saveVoxelMap()
{
	std::ostringstream ss;
	std::vector<unsigned char> image;
	static const unsigned char pal[30]=
	{255,255,255, 224,224,224,  128,160,255,  255,160,128, 128,255,128, 192,0,255,  255,255,255, 255,255,255,  224,192,0,  255,64,128 };

	Tile *tile;

	for (int z = 0; z < _save->getMapSizeZ()*12; ++z)
	{
		image.clear();

		for (int y = 0; y < _save->getMapSizeY()*16; ++y)
		{
			for (int x = 0; x < _save->getMapSizeX()*16; ++x)
			{
				int test = _save->getTileEngine()->voxelCheck(Position(x,y,z*2),0,0) +1;
				float dist=1;
				if (x%16==15)
				{
					dist*=0.9f;
				}
				if (y%16==15)
				{
					dist*=0.9f;
				}

				if (test == V_OUTOFBOUNDS)
				{
					tile = _save->getTile(Position(x/16, y/16, z/12));
					if (tile->getUnit())
					{
						if (tile->getUnit()->getFaction()==FACTION_NEUTRAL) test=9;
						else
						if (tile->getUnit()->getFaction()==FACTION_PLAYER) test=8;
					}
					else
					{
						tile = _save->getBelowTile(tile);
						if (tile && tile->getUnit())
						{
							if (tile->getUnit()->getFaction()==FACTION_NEUTRAL) test=9;
							else
							if (tile->getUnit()->getFaction()==FACTION_PLAYER) test=8;
						}
					}
				}

				image.push_back((int)((float)pal[test*3+0]*dist));
				image.push_back((int)((float)pal[test*3+1]*dist));
				image.push_back((int)((float)pal[test*3+2]*dist));
			}
		}

		ss.str("");
		ss << Options::getMasterUserFolder() << "voxel" << std::setfill('0') << std::setw(2) << z << ".png";
		std::vector<unsigned char> out;
		unsigned error = lodepng::encode(out, image, _save->getMapSizeX()*16, _save->getMapSizeY()*16, LCT_RGB);
		if (error)
		{
			Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
		}
		CrossPlatform::writeFile(ss.str(), out);
	}
	return;
}

/**
 * Adds a new popup window to the queue
 * (this prevents popups from overlapping).
 * @param state Pointer to popup state.
 */
void BattlescapeState::popup(State *state)
{
	_popups.push_back(state);
}

/**
 * Finishes up the current battle, shuts down the battlescape
 * and presents the debriefing screen for the mission.
 * @param abort Was the mission aborted?
 * @param inExitArea Number of soldiers in the exit area OR number of survivors when battle finished due to either all aliens or objective being destroyed.
 */
void BattlescapeState::stageRefused(const std::string &error)
{
	// this battle is half taken apart: nothing of it is run or drawn from here on
	_stageRefused = true;
	_animTimer->stop();
	_gameTimer->stop();
	_map->setVisible(false);
	if (!CrossPlatform::fileExists(Options::getMasterUserFolder() + BattlescapeGenerator::STAGE_KEEP))
	{
		// nothing to go back to (the record was written before the stage was taken apart, and is gone since)
		throw Exception(error);
	}
	if (stageRefusals == 0)
	{
		// the battle comes back as it was before the stage ended, by the load every save goes through
		++stageRefusals;
		stageNotice = true;
		_game->pushState(new LoadGameState(OPT_BATTLESCAPE, BattlescapeGenerator::STAGE_KEEP, _palette));
		return;
	}
	// Refused again with no decision of the player in between: the battle that came back ends on its own (its last
	// enemy is dead, its turns are up) and would be refused for ever. It stays in its save, the game goes to the menu
	stageRefusals = 0;
	stageNotice = false;
	stageKeepOwner = nullptr;
	Screen::updateScale(Options::geoscapeScale, Options::baseXGeoscape, Options::baseYGeoscape, true);
	_game->getScreen()->resetDisplay(false);
	_stageToMenu = true;
	_game->setState(new MainMenuState);
	_game->pushState(BattlescapeGenerator::refusalMessage(_game, _palette, false, "STR_NEXT_STAGE_GENERATION_FAILED_MENU"));
}

void BattlescapeState::finishBattle(bool abort, int inExitArea)
{
	AiProbe::battleOver(this, _save, abort);
	bool isPreview = _save->isPreview();

	// where the battle goes from here is known before anything of it is taken apart: a battle with a next stage is kept
	// whole first (BattlescapeGenerator::keepStage), to come back if that stage cannot be generated
	AlienDeployment *ruleDeploy = _game->getMod()->getDeployment(_save->getMissionType());
	if (!ruleDeploy)
	{
		for (auto* ufo : *_game->getSavedGame()->getUfos())
		{
			if (ufo->isInBattlescape())
			{
				std::string ufoMissionName = ufo->getRules()->getType();
				if (!_save->getAlienCustomMission().empty())
				{
					// fake underwater UFO
					ufoMissionName = _save->getAlienCustomMission();
				}
				ruleDeploy = _game->getMod()->getDeployment(ufoMissionName);
				break;
			}
		}
	}
	std::string nextStage;
	if (ruleDeploy)
	{
		nextStage = ruleDeploy->getNextStage();
	}
	const bool toNextStage = !nextStage.empty() && inExitArea && !isPreview;
	if (toNextStage && !BattlescapeGenerator::keepStage(_game, stageKeepOwner == _game->getSavedGame()))
	{
		// nothing to come back to (no room on the disk, the folder cannot be written): what the next stage does to this
		// battle cannot be undone, so it is not begun. The battle stays as it is, the player is told and may try again
		_save->setAborted(false);
		popup(new InfoboxOKState(tr("STR_NEXT_STAGE_KEEP_FAILED")));
		return;
	}
	if (!toNextStage && stageKeepOwner == _game->getSavedGame())
	{
		// the battle that came back from its record ends another way: the record is of no battle any more
		CrossPlatform::deleteFile(Options::getMasterUserFolder() + BattlescapeGenerator::STAGE_KEEP);
		stageKeepOwner = nullptr;
	}

	while (!_game->isState(this))
	{
		_game->popState();
	}
	_game->getCursor()->setVisible(true);
	if (_save->getAmbientSound() != Mod::NO_SOUND)
	{
		_game->getMod()->getSoundByDepth(0, _save->getAmbientSound())->stopLoop();
	}

	// reset touch flags
	_game->resetTouchButtonFlags();

	// dear civilians and summoned player units,
	// please drop all borrowed xcom equipment now, so that we can recover it
	// thank you!
	std::vector<BattleItem*> itemsToDrop;
	for (auto* unit : *_save->getUnits())
	{
		bool relevantUnitType = unit->getOriginalFaction() == FACTION_NEUTRAL || unit->isSummonedPlayerUnit();
		if (relevantUnitType && !unit->isOut())
		{
			itemsToDrop.clear();
			for (auto* item : *unit->getInventory())
			{
				if (item->getXCOMProperty() || item->getUnit())
				{
					itemsToDrop.push_back(item);
				}
			}
			for (auto* xcomItem : itemsToDrop)
			{
				_save->getTileEngine()->itemDrop(unit->getTile(), xcomItem, false);
			}
		}
	}

	// let's count summoned player-controlled VIPs before we remove them :)
	_battleGame->tallySummonedVIPs();
	// this removes player-controlled VIPs (not civilian VIPs)
	_battleGame->removeSummonedPlayerUnits();

	if (toNextStage)
	{
		// if there is a next mission stage + we have people in exit area OR we killed all aliens, load the next stage
		_popups.clear();
		_save->setMissionType(nextStage);
		BattlescapeGenerator bgen = BattlescapeGenerator(_game);
		std::string error;
		if (!bgen.nextStageOrRefuse(error))
		{
			stageRefused(error);
			return;
		}
		CrossPlatform::deleteFile(Options::getMasterUserFolder() + BattlescapeGenerator::STAGE_KEEP);
		stageKeepOwner = nullptr;
		_game->popState();
		_game->pushState(new BriefingState(0, 0));
	}
	else
	{
		_popups.clear();
		_animTimer->stop();
		_gameTimer->stop();
		_game->popState();
		if (isPreview)
		{
			// skip Debriefing
			Screen::updateScale(Options::geoscapeScale, Options::baseXGeoscape, Options::baseYGeoscape, true);
			_game->getScreen()->resetDisplay(false);

			// Restore the cursor in case something weird happened
			_game->getCursor()->setVisible(true);

			// delete SavedBattleGame
			_game->getSavedGame()->setBattleGame(0);

			// unmark all craft and all bases (current craft would be enough, but better safe than sorry)
			for (auto* xbase : *_game->getSavedGame()->getBases())
			{
				xbase->setInBattlescape(false);
				for (auto* craft : *xbase->getCrafts())
				{
					craft->setInBattlescape(false);
				}
			}

			// reset the music
			_game->getMod()->playMusic("GMGEO");
			return;
		}
		_game->pushState(new DebriefingState);
		std::string cutscene;
		if (ruleDeploy)
		{
			if (abort)
			{
				cutscene = ruleDeploy->getAbortCutscene();
			}
			else if (inExitArea == 0)
			{
				cutscene = ruleDeploy->getLoseCutscene();
			}
			else
			{
				cutscene = ruleDeploy->getWinCutscene();
			}
		}
		if (!cutscene.empty())
		{
			// if cutscene is "wingame" or "losegame", then the DebriefingState
			// pushed above will get popped without being shown.  otherwise
			// it will get shown after the cutscene.
			_game->pushState(new CutsceneState(cutscene));

			const RuleVideo *videoRule = _game->getMod()->getVideo(cutscene, true);
			if (videoRule->getWinGame())
			{
				_game->getSavedGame()->setEnding(END_WIN);
			}
			else if (videoRule->getLoseGame())
			{
				_game->getSavedGame()->setEnding(END_LOSE);
			}
			// Autosave if game is over
			if (_game->getSavedGame()->getEnding() != END_NONE && _game->getSavedGame()->isIronman())
			{
				_game->pushState(new SaveGameState(OPT_BATTLESCAPE, SAVE_IRONMAN, _palette));
			}
		}
	}
}

/**
 * Shows the launch button.
 * @param show Show launch button?
 */
void BattlescapeState::showLaunchButton(bool show)
{
	_btnLaunch->setVisible(show);
}

/**
 * Clears mouse-scrolling state (isMouseScrolling).
 */
void BattlescapeState::clearMouseScrollingState()
{
	_isMouseScrolling = false;
}

/**
 * Returns a pointer to the battlegame, in case we need its functions.
 */
BattlescapeGame *BattlescapeState::getBattleGame()
{
	return _battleGame;
}

/**
 * Handler for the mouse moving over the icons, disabling the tile selection cube.
 * @param action Pointer to an action.
 */
void BattlescapeState::mouseInIcons(Action *)
{
	_mouseOverIcons = true;
}

/**
 * Handler for the mouse going out of the icons, enabling the tile selection cube.
 * @param action Pointer to an action.
 */
void BattlescapeState::mouseOutIcons(Action *)
{
	_mouseOverIcons = false;
}

/**
 * Checks if the mouse is over the icons.
 * @return True, if the mouse is over the icons.
 */
bool BattlescapeState::getMouseOverIcons() const
{
	return _mouseOverIcons || _mouseOverPanelArrow;
}

/**
 * HD interface: the panel's arrow slides the panel down off the screen, or back up.
 * @param action Pointer to an action.
 */
void BattlescapeState::mouseInPanelArrow(Action *)
{
	_mouseOverPanelArrow = true;
}

void BattlescapeState::mouseOutPanelArrow(Action *)
{
	_mouseOverPanelArrow = false;
}

void BattlescapeState::btnPanelHideClick(Action *)
{
	_panelTarget = _panelTarget ? 0 : _icons->getHeight();
	_panelAutoHid = false; // the player has taken the panel into his own hands
	_panelMovedAt = SDL_GetTicks();
}

/**
 * HD interface: moves the panel and what stands on it to `shift` base pixels below its place.
 * @param shift How far down, base pixels.
 */
void BattlescapeState::movePanel(int shift)
{
	if (_panelSurfaces.empty())
	{
		// what stands on the panel: what resize() moves with it, less what hangs above it (the visible units' buttons)
		// and the warning, which must stay readable; the arrow goes down with it to the screen's edge
		for (Surface *s : _surfaces)
		{
			if (s == _map || s == _hdTurnMark || s == _btnCtrl || s == _btnAlt || s == _btnShift || s == _btnRMB || s == _btnMMB ||
				s == _btnPsi || s == _btnLaunch || s == _btnSpecial || s == _btnSkills || s == _txtDebug || s == _warning)
			{
				continue;
			}
			if (s != _btnPanelHide && s->getY() + s->getHeight() <= _icons->getY())
			{
				continue;
			}
			_panelSurfaces.push_back(s);
		}
	}
	const int dy = shift - _panelShift;
	for (Surface *s : _panelSurfaces)
	{
		s->setY(s->getY() + dy);
	}
	_panelShift = shift;
	_btnPanelHide->setDown(shift > 0);
}

/**
 * Determines whether the player is allowed to press buttons.
 * Buttons are disabled in the middle of a shot, during the alien turn,
 * and while a player's units are panicking.
 * The save button is an exception as we want to still be able to save if something
 * goes wrong during the alien turn, and submit the save file for dissection.
 * @param allowSaving True, if the help button was clicked.
 * @return True if the player can still press buttons.
 */
bool BattlescapeState::allowButtons(bool allowSaving) const
{
	return ((allowSaving || _save->getSide() == FACTION_PLAYER || _save->getDebugMode())
		&& (_battleGame->getPanicHandled() || _firstInit )
		&& (allowSaving || !_battleGame->isBusy() || _firstInit)
		&& (_map->getProjectile() == 0));
}

/**
 * Reserves time units for kneeling.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnReserveKneelClick(Action *action)
{
	if (allowButtons())
	{
		SDL_Event ev;
		ev.type = SDL_MOUSEBUTTONDOWN;
		ev.button.button = SDL_BUTTON_LEFT;
		Action a = Action(&ev, 0.0, 0.0, 0, 0);
		action->getSender()->mousePress(&a, this);
		_battleGame->setKneelReserved(!_battleGame->getKneelReserved());

		_btnReserveKneel->toggle(_battleGame->getKneelReserved());

		// update any path preview
		if (_battleGame->getPathfinding()->isPathPreviewed())
		{
			_battleGame->getPathfinding()->refreshPath();
		}
	}
}

/**
 * Removes all time units.
 * @param action Pointer to an action.
 */
void BattlescapeState::btnZeroTUsClick(Action *action)
{
	if (allowButtons())
	{
		SDL_Event ev;
		ev.type = SDL_MOUSEBUTTONDOWN;
		ev.button.button = SDL_BUTTON_LEFT;
		Action a = Action(&ev, 0.0, 0.0, 0, 0);
		action->getSender()->mousePress(&a, this);
		if (_battleGame->getSave()->getSelectedUnit())
		{
			_battleGame->getSave()->getSelectedUnit()->clearTimeUnits();
			updateSoldierInfo();
		}
	}
}

/**
* Shows a tooltip with extra information (used for medikit-type equipment).
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipInExtra(Action *action, bool leftHand, bool special)
{
	if (allowButtons() && Options::battleTooltips)
	{
		// no one selected... do normal tooltip
		if(!playableUnitSelected())
		{
			_currentTooltip = action->getSender()->getTooltip();
			_txtTooltip->setText(tr(_currentTooltip));
			return;
		}

		BattleUnit *selectedUnit = _save->getSelectedUnit();
		BattleItem *weapon;
		if (leftHand)
		{
			weapon = selectedUnit->getLeftHandWeapon();
		}
		else if (special)
		{
			BattleType type;
			weapon = selectedUnit->getSpecialIconWeapon(type);
		}
		else
		{
			weapon = selectedUnit->getRightHandWeapon();
		}

		// no weapon selected... do normal tooltip
		if(!weapon)
		{
			_currentTooltip = action->getSender()->getTooltip();
			_txtTooltip->setText(tr(_currentTooltip));
			return;
		}

		auto* weaponRule = weapon->getRules();

		// find the target unit
		if (weaponRule->getBattleType() == BT_MEDIKIT)
		{
			BattleUnit *targetUnit = 0;

			// search for target on the ground
			bool onGround = false;
			for (auto* bu : *_save->getUnits())
			{
				if (targetUnit) break; // loop finished
				// we can heal a unit that is at the same position, unconscious and healable(=woundable)
				if (bu->getPosition() == selectedUnit->getPosition() && bu != selectedUnit && bu->getStatus() == STATUS_UNCONSCIOUS && (bu->isWoundable() || weaponRule->getAllowTargetImmune()) && weaponRule->getAllowTargetGround())
				{
					if (bu->isBigUnit())
					{
						// never EVER apply anything to 2x2 units on the ground
						continue;
					}
					if ((weaponRule->getAllowTargetFriendGround() && bu->getOriginalFaction() == FACTION_PLAYER) ||
						(weaponRule->getAllowTargetNeutralGround() && bu->getOriginalFaction() == FACTION_NEUTRAL) ||
						(weaponRule->getAllowTargetHostileGround() && bu->getOriginalFaction() == FACTION_HOSTILE))
					{
						targetUnit = bu;
						onGround = true;
					}
				}
			}

			// search for target in front of the selected unit
			if (!targetUnit && weaponRule->getAllowTargetStanding())
			{
				Position dest;
				if (_save->getTileEngine()->validMeleeRange(
					selectedUnit->getPosition(),
					selectedUnit->getDirection(),
					selectedUnit,
					0, &dest, false))
				{
					Tile *tile = _save->getTile(dest);
					if (tile != 0 && tile->getUnit() && (tile->getUnit()->isWoundable() || weaponRule->getAllowTargetImmune()))
					{
						if ((weaponRule->getAllowTargetFriendStanding() && tile->getUnit()->getOriginalFaction() == FACTION_PLAYER) ||
							(weaponRule->getAllowTargetNeutralStanding() && tile->getUnit()->getOriginalFaction() == FACTION_NEUTRAL) ||
							(weaponRule->getAllowTargetHostileStanding() && tile->getUnit()->getOriginalFaction() == FACTION_HOSTILE))
						{
							targetUnit = tile->getUnit();
						}
					}
				}
			}

			_currentTooltip = action->getSender()->getTooltip();
			std::ostringstream tooltipExtra;
			tooltipExtra << tr(_currentTooltip);

			// target unit found
			if (targetUnit)
			{
				if (targetUnit->getOriginalFaction() == FACTION_HOSTILE) {
					_txtTooltip->setColor(Palette::blockOffset(_medikitRed));
					tooltipExtra << tr("STR_TARGET_ENEMY");
				} else if (targetUnit->getOriginalFaction() == FACTION_NEUTRAL) {
					_txtTooltip->setColor(Palette::blockOffset(_medikitOrange));
					tooltipExtra << tr("STR_TARGET_NEUTRAL");
				} else if (targetUnit->getOriginalFaction() == FACTION_PLAYER) {
					_txtTooltip->setColor(Palette::blockOffset(_medikitGreen));
					tooltipExtra << tr("STR_TARGET_FRIEND");
				}
				if (onGround) tooltipExtra << tr("STR_TARGET_ON_THE_GROUND");
				_txtTooltip->setText(tooltipExtra.str());
			}
			else
			{
				// target unit not found => selected unit is the target (if self-heal is possible)
				if (weaponRule->getAllowTargetSelf())
				{
					targetUnit = selectedUnit;
					_txtTooltip->setColor(Palette::blockOffset(_medikitBlue));
					tooltipExtra << tr("STR_TARGET_YOURSELF");
					if (onGround) tooltipExtra << tr("STR_TARGET_ON_THE_GROUND");
					_txtTooltip->setText(tooltipExtra.str());
				}
				else
				{
					// cannot use the weapon (medikit) on anyone
					_currentTooltip = action->getSender()->getTooltip();
					_txtTooltip->setText(tr(_currentTooltip));
				}
			}
		}
		else
		{
			// weapon is not of medikit battle type
			_currentTooltip = action->getSender()->getTooltip();
			_txtTooltip->setText(tr(_currentTooltip));
		}
	}
}

/**
* Shows a tooltip with extra information (used for medikit-type equipment).
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipInExtraLeftHand(Action *action)
{
	txtTooltipInExtra(action, true);
}

/**
* Shows a tooltip with extra information (used for medikit-type equipment).
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipInExtraRightHand(Action *action)
{
	txtTooltipInExtra(action, false);
}

/**
* Shows a tooltip with extra information (used for medikit-type equipment).
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipInExtraSpecial(Action *action)
{
	txtTooltipInExtra(action, false, true);
}

/**
* Shows a tooltip for the End Turn button.
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipInEndTurn(Action *action)
{
	if (allowButtons() && Options::battleTooltips)
	{
		_currentTooltip = action->getSender()->getTooltip();

		std::ostringstream ss;
		ss << tr(_currentTooltip);
		ss << " ";
		ss << _save->getTurn();
		if (_save->getTurnLimit() > 0)
		{
			ss << "/" << _save->getTurnLimit();
		}

		_txtTooltip->setText(ss.str().c_str());
	}
}

/**
* Shows a tooltip for the appropriate button.
* @param action Pointer to an action.
*/
void BattlescapeState::txtTooltipIn(Action *action)
{
	if (allowButtons() && Options::battleTooltips)
	{
		_currentTooltip = action->getSender()->getTooltip();
		_txtTooltip->setText(tr(_currentTooltip));
	}
}

/**
 * Clears the tooltip text.
 * @param action Pointer to an action.
 */
void BattlescapeState::txtTooltipOut(Action *action)
{
	// reset color
	_txtTooltip->setColor(_tooltipDefaultColor);

	if (allowButtons() && Options::battleTooltips)
	{
		if (_currentTooltip == action->getSender()->getTooltip())
		{
			_txtTooltip->setText("");
		}
	}
}

/**
 * Updates the scale.
 * @param dX delta of X;
 * @param dY delta of Y;
 */
void BattlescapeState::resize(int &dX, int &dY)
{
	dX = Options::baseXResolution;
	dY = Options::baseYResolution;
	int divisor = 1;
	double pixelRatioY = 1.0;

	if (Options::nonSquarePixelRatio)
	{
		pixelRatioY = 1.2;
	}
	switch (Options::battlescapeScale)
	{
	case SCALE_SCREEN_DIV_10:
		divisor = 10;
		break;
	case SCALE_SCREEN_DIV_8:
		divisor = 8;
		break;
	case SCALE_SCREEN_DIV_6:
		divisor = 6;
		break;
	case SCALE_SCREEN_DIV_5:
		divisor = 5;
		break;
	case SCALE_SCREEN_DIV_4:
		divisor = 4;
		break;
	case SCALE_SCREEN_DIV_3:
		divisor = 3;
		break;
	case SCALE_SCREEN_DIV_2:
		divisor = 2;
		break;
	case SCALE_SCREEN:
		break;
	default:
		dX = 0;
		dY = 0;
		return;
	}

	Options::baseXResolution = std::max(Screen::ORIGINAL_WIDTH, Options::displayWidth / divisor);
	Options::baseYResolution = std::max(Screen::ORIGINAL_HEIGHT, (int)(Options::displayHeight / pixelRatioY / divisor));

	dX = Options::baseXResolution - dX;
	dY = Options::baseYResolution - dY;
	_map->setWidth(Options::baseXResolution);
	_map->setHeight(Options::baseYResolution);
	if (_hdTurnMark)
	{
		_hdTurnMark->setWidth(Options::baseXResolution); // the mark stays as big as the screen, at its corner
		_hdTurnMark->setHeight(Options::baseYResolution);
	}
	_map->getCamera()->resize();
	_map->getCamera()->jumpXY(dX/2 * _map->getScale(), dY/2 * _map->getScale());

	for (auto* surf : _surfaces)
	{
		if (surf == _btnCtrl || surf == _btnAlt || surf == _btnShift || surf == _btnRMB || surf == _btnMMB || surf == _hdTurnMark)
		{
			continue;
		}
		if (surf != _map && surf != _btnPsi && surf != _btnLaunch && surf != _btnSpecial && surf != _btnSkills && surf != _txtDebug)
		{
			surf->setX(surf->getX() + dX / 2);
			surf->setY(surf->getY() + dY);
		}
		else if (surf != _map && surf != _txtDebug)
		{
			surf->setX(surf->getX() + dX);
		}
	}

	for (auto& pos : _posSpecialActions)
	{
		pos += dX;
	}

}

/**
 * Move the mouse back to where it started after we finish drag scrolling.
 * @param action Pointer to an action.
 */
void BattlescapeState::stopScrolling(Action *action)
{
	if (Options::battleDragScrollInvert)
	{
		SDL_WarpMouse(_xBeforeMouseScrolling, _yBeforeMouseScrolling);
		action->setMouseAction(_xBeforeMouseScrolling, _yBeforeMouseScrolling, _map->getX(), _map->getY());
		_battleGame->setupCursor();
		if (_battleGame->getCurrentAction()->actor == 0 && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()))
		{
			getMap()->setCursorType(CT_NORMAL);
		}
	}
	else
	{
		SDL_WarpMouse(_cursorPosition.x, _cursorPosition.y);
		action->setMouseAction(_cursorPosition.x, _cursorPosition.y, _map->getX(), _map->getY());
		_map->setSelectorPosition((int)action->getAbsoluteXMouse() * _map->getScale(), (int)action->getAbsoluteYMouse() * _map->getScale());
	}
	// reset our "mouse position stored" flag
	_cursorPosition.z = 0;
}

/**
 * Autosave the game the next time the battlescape is displayed.
 */
void BattlescapeState::autosave(int currentTurn)
{
	_autosave = currentTurn;
}

/**
 * Is busy?
 */
bool BattlescapeState::isBusy() const
{
	return (_map->getCursorType() == CT_NONE || _battleGame->isBusy());
}

}
