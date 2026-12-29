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
#include <sstream>
#include <set>
#include <algorithm>
#include "BattlescapeGame.h"
#include "Inventory.h"
#include "BattlescapeState.h"
#include "AiProbe.h"
#include "AiCoverMap.h"
#include "CollapsePilot.h"
#include "Map.h"
#include "Camera.h"
#include "NextTurnState.h"
#include "BattleState.h"
#include "UnitTurnBState.h"
#include "UnitWalkBState.h"
#include "UnitTeleportingState.h"
#include "ProjectileFlyBState.h"
#include "MeleeAttackBState.h"
#include "PsiAttackBState.h"
#include "ExplosionBState.h"
#include "TileEngine.h"
#include "UnitInfoState.h"
#include "UnitDieBState.h"
#include "UnitPanicBState.h"
#include "AIModule.h"
#include "Pathfinding.h"
#include "../Mod/AlienDeployment.h"
#include "../Engine/Game.h"
#include "../Engine/Language.h"
#include "../Engine/Sound.h"
#include "../Mod/Mod.h"
#include "../Interface/Cursor.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Mod/RuleItem.h"
#include "../Mod/RuleInventory.h"
#include "../Mod/RuleSoldier.h"
#include "../Mod/Armor.h"
#include "../Engine/Options.h"
#include "../Engine/RNG.h"
#include "InfoboxState.h"
#include "InfoboxOKState.h"
#include "UnitFallBState.h"
#include "../Engine/Logger.h"
#include "../Savegame/BattleUnitStatistics.h"
#include "ConfirmEndMissionState.h"
#include "../fmath.h"
#include "../Mod/LuaHost.h"

namespace OpenXcom
{

bool BattlescapeGame::_debugPlay = false;

// "an item on this tile is not to be tried again by this side this turn" is kept apart from
// the blast flag of the tile. The flag is read by the blast estimate, the ambush, the escape and the patrol, and a tile with
// an item nobody could reach is not a tile about to explode. Tiles are kept by index, emptied when the side or the turn
// changes and when a battle starts. No RNG.
namespace
{
std::set<int> noItemTiles;
/// (unit id, tile index): no route to the item on that tile was found for that unit this turn.
std::set<std::pair<int, int> > noItemRoutes;
int noItemKey = -1;
void noItemSync(SavedBattleGame *save)
{
	const int key = save->getTurn() * 4 + (int)save->getSide();
	if (key != noItemKey)
	{
		noItemKey = key;
		noItemTiles.clear();
		noItemRoutes.clear();
	}
}
/// The item on this tile is given up for the rest of the side's turn.
void itemTileGiveUp(SavedBattleGame *save, Tile *tile)
{
	noItemSync(save);
	noItemTiles.insert(save->getTileIndex(tile->getPosition()));
}
/// Is an item on this tile out of the question: a blast is expected there or it was given up.
bool itemTileOut(SavedBattleGame *save, const Tile *tile)
{
	if (tile->getDangerous())
	{
		return true;
	}
	noItemSync(save);
	return noItemTiles.count(save->getTileIndex(tile->getPosition())) != 0;
}
}


/// N4 (L2M3), R2: the hostile side's actions per selection (OXCE: 2).
static const int FOE_ACTIONS = 4;

/**
 * Update value of TU and Energy
 */
void BattleActionCost::updateTU()
{
	if (actor && skillRules)
	{
		*(RuleItemUseCost*)this = actor->getActionTUs(type, skillRules);
	}
	else if (actor && weapon)
	{
		*(RuleItemUseCost*)this = actor->getActionTUs(type, weapon);
	}
	else
	{
		clearTU();
	}
}

/**
 * Clean up action cost.
 */
void BattleActionCost::clearTU()
{
	*(RuleItemUseCost*)this = RuleItemUseCost();
}

/**
 * Test if action can be performed.
 * @param message optional message with error condition.
 * @return Unit have enough stats to perform action.
 */
bool BattleActionCost::haveTU(std::string *message)
{
	if (!skillRules && Time <= 0)
	{
		//no action, no message
		return false;
	}
	if (actor->getTimeUnits() < Time)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_TIME_UNITS";
		}
		return false;
	}
	if (actor->getEnergy() < Energy)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_ENERGY";
		}
		return false;
	}
	if (actor->getMorale() < Morale)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_MORALE";
		}
		return false;
	}
	if (actor->getHealth() <= Health)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_HEALTH";
		}
		return false;
	}
	if (actor->getMana() < Mana)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_MANA";
		}
		return false;
	}
	if (actor->getHealth() - actor->getStunlevel() <= Stun + Health)
	{
		if (message)
		{
			*message = "STR_NOT_ENOUGH_STUN";
		}
		return false;
	}
	return true;
}

/**
 * Spend cost of action if unit have enough stats.
 * @param message optional message with error condition.
 * @return Action was performed.
 */
bool BattleActionCost::spendTU(std::string *message)
{
	if (haveTU(message))
	{
		actor->spendCost(*this);
		return true;
	}
	return false;
}

/**
 * Initializes all the elements in the Battlescape screen.
 * @param save Pointer to the save game.
 * @param parentState Pointer to the parent battlescape state.
 */
BattlescapeGame::BattlescapeGame(SavedBattleGame *save, BattlescapeState *parentState) :
	_save(save), _parentState(parentState),
	_playerPanicHandled(true), _AIActionCounter(0), _AISecondMove(false), _playedAggroSound(false),
	_endTurnRequested(false), _endConfirmationHandled(false), _allEnemiesNeutralized(false)
{
	if (_save->isPreview())
	{
		_allEnemiesNeutralized = true; // just in case
	}
	noItemTiles.clear();
	noItemRoutes.clear();
	noItemKey = -1;

	_currentAction.actor = 0;
	_currentAction.targeting = false;
	_currentAction.type = BA_NONE;
	_currentAction.skillRules = nullptr;

	_debugPlay = false;

	CollapsePilot::begin(_save);

	checkForCasualties(nullptr, BattleActionAttack{ }, true);
	cancelCurrentAction();
}


/**
 * Delete BattlescapeGame.
 */
BattlescapeGame::~BattlescapeGame()
{
	for (auto* bs : _states)
	{
		delete bs;
	}
	cleanupDeleted();
}

/**
 * Checks for units panicking or falling and so on.
 */
int BattlescapeGame::think()
{
	int ret = -1;
	// nothing is happening - see if we need some alien AI or units panicking or what have you
	if (_states.empty())
	{
		if (auto *lua = getMod()->getLuaHost())
		{
			lua->runQueue(_save);
			if (auto *screen = lua->nextScreen())
			{
				_parentState->popup(screen);
			}
			else if (lua->wantsEndTurn())
			{
				// the player's button (BattlescapeState::btnEndTurnClick) is dead until the panicking ones are over, so is this;
				// not the button itself: it is a decision of the player, which lets a refused stage be tried for ever
				if (_save->getSide() != FACTION_PLAYER)
				{
					lua->forgetEndTurn();
				}
				else if (_playerPanicHandled)
				{
					lua->forgetEndTurn();
					_parentState->getMap()->getCamera()->stopKeyScrolling();
					requestEndTurn(false);
					return ret;
				}
			}
		}
		if (_save->getUnitsFalling())
		{
			statePushFront(new UnitFallBState(this));
			_save->setUnitsFalling(false);
			return ret;
		}
		CollapsePilot::idle(_save);
		AiProbe::panicState(_save, _playerPanicHandled);
		// the AI test bench's bot plays the player: its panicking units first, as the player branch below (PANIC_TURN_FIX)
		if (_save->getSide() == FACTION_PLAYER && !_playerPanicHandled && AiProbe::botTurn(_save) && AiProbe::panicTurnFix())
		{
			_playerPanicHandled = handlePanickingPlayer();
			_save->getBattleState()->updateSoldierInfo();
		}
		// it's a non player side (ALIENS or CIVILIANS), or the AI test bench's bot plays the player
		else if (_save->getSide() != FACTION_PLAYER || AiProbe::botTurn(_save))
		{
			auto sideBackup = _save->getSide();
			_save->resetUnitHitStates();
			if (!_debugPlay)
			{
				if (_save->getSelectedUnit())
				{
					if (!handlePanickingUnit(_save->getSelectedUnit()))
					{
						handleAI(_save->getSelectedUnit());

						// calculate AI progress
						int units = 0;
						int total = 0;
						for (auto* bu : *_save->getUnits())
						{
							if (bu->getFaction() == sideBackup && !bu->isOut())
							{
								units++;
								total += (bu->reselectAllowed() && (bu->getBaseStats()->tu > 0)) ? bu->getTimeUnits() * 100 / bu->getBaseStats()->tu : 0;
							}
						}
						ret = units > 0 ? total / units : 0;
						//Log(LOG_INFO) << "units: " << units << " total: " << total << " ret: " << ret;
					}
				}
				else
				{
					if (_save->selectNextPlayerUnit(true, _AISecondMove) == 0)
					{
						if (!_save->getDebugMode())
						{
							_endTurnRequested = true;
							statePushBack(0); // end AI turn
						}
						else
						{
							_save->selectNextPlayerUnit();
							_debugPlay = true;
						}
					}
				}
			}
		}
		else
		{
			// it's a player side && we have not handled all panicking units
			if (!_playerPanicHandled)
			{
				_playerPanicHandled = handlePanickingPlayer();
				_save->getBattleState()->updateSoldierInfo();
			}
		}
	}

	return ret;
}

/**
 * Initializes the Battlescape game.
 */
void BattlescapeGame::init()
{
	if (_save->getSide() == FACTION_PLAYER && _save->getTurn() > 1)
	{
		_playerPanicHandled = false;
	}
}

/**
 * The bench bot (OXCE_AI_CAREFUL) ends a unit's turn facing the nearest enemy its side sees now:
 * reaction fire looks that way and hits land on the front armor instead of the rear.
 * The turn is paid by the player's rule (UnitTurnBState charges time units); once per unit per turn.
 * @param unit Unit that has finished its actions.
 * @return True if a turn was queued.
 */
bool BattlescapeGame::carefulGuard(BattleUnit *unit)
{
	if (!AiProbe::careful(unit) || unit->isOut())
	{
		return false;
	}
	if (_guardedTurn != _save->getTurn())
	{
		_guardedTurn = _save->getTurn();
		_guardedUnits.clear();
	}
	if (std::find(_guardedUnits.begin(), _guardedUnits.end(), unit->getId()) != _guardedUnits.end())
	{
		return false;
	}
	_guardedUnits.push_back(unit->getId());
	const BattleUnit *threat = nullptr;
	int best = 1 << 30;
	for (auto* bu : *_save->getUnits())
	{
		// only what the bot's side sees now: no knowledge a player would not have
		if (bu->getFaction() != FACTION_HOSTILE || bu->isOut() || !bu->getVisible())
		{
			continue;
		}
		int d = Position::distanceSq(unit->getPosition(), bu->getPosition());
		if (d < best)
		{
			best = d;
			threat = bu;
		}
	}
	// none in sight: where the side last saw the enemy nearest to reaching this unit (OXCE_AI_WATCH) - melee comes to the back
	Position target;
	if (threat)
	{
		target = threat->getPosition();
	}
	else if (!AiProbe::watchPoint(_save, unit, target))
	{
		return false;
	}
	// the whole turn must be affordable: UnitTurnBState short of time units mid-turn waits for the player's panic check,
	// which never comes on the bot's turn, and the battle hangs
	const int diff = std::abs(unit->directionTo(target) - unit->getDirection());
	const int steps = std::min(diff, 8 - diff);
	if (steps == 0 || unit->getTimeUnits() < steps * unit->getTurnCost())
	{
		return false;
	}
	BattleAction turn;
	turn.actor = unit;
	turn.type = BA_TURN;
	turn.target = target;
	AiProbe::tally(unit, threat ? "guard" : "watch");
	statePushBack(new UnitTurnBState(this, turn));
	return true;
}


/**
 * Handles the processing of the AI states of a unit.
 * @param unit Pointer to a unit.
 */
void BattlescapeGame::handleAI(BattleUnit *unit)
{
	if (AiProbe::r2Foe(unit))
	{
		return handleAI_r2(unit);
	}
	std::ostringstream ss;

	AiProbe::passStartNote(_save, unit); // P0-D: the first unit of a side's turn - where its traversal began
#ifdef OXCE_AI_DEV
	AiCoverMap::update(_save); // the enemy's cover map (OXCE_AI_COVERMAP): built on the first decision, refreshed after
#endif
	if (unit->getTimeUnits() <= 5)
	{
		unit->dontReselect();
	}
	// COUNTER_FIX (clean1: always in the bench): a counter another unit left (it died, fell unconscious, lost the selection) does not carry over
	if (AiProbe::counterCheck(_save, unit, _AIActionCounter))
	{
		_AIActionCounter = 0;
	}
	if (_AIActionCounter >= AiProbe::maxActions(unit) || !unit->reselectAllowed() || unit->getTurnsSinceStunned() == 0) //stun check for restoring OXC behavior that AI does not attack after waking up even having full TU
	{
		if (carefulGuard(unit))
		{
			return;
		}
		if (_save->selectNextPlayerUnit(true, _AISecondMove) == 0)
		{
			if (!_save->getDebugMode())
			{
				_endTurnRequested = true;
				statePushBack(0); // end AI turn
			}
			else
			{
				_save->selectNextPlayerUnit();
				_debugPlay = true;
			}
		}
		if (_save->getSelectedUnit())
		{
			_parentState->updateSoldierInfo();
			getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
			// P0-D (clean2): the second pass begins when the selection wrapped round (the bot's turn: by index, upstream: by id)
			if (AiProbe::secondPassWrapped(_save, unit, _save->getSelectedUnit()))
			{
				_AISecondMove = true;
			}
		}
		_AIActionCounter = 0;
		return;
	}

	unit->setVisible(false); //Possible TODO: check number of player unit observers, then hide the unit if no one can see it. Should then be able to skip the next FOV call.

	_save->getTileEngine()->calculateFOV(unit->getPosition(), 1, false); // might need this populate _visibleUnit for a newly-created alien.
		// it might also help chryssalids realize they've zombified someone and need to move on
		// it should also hide units when they've killed the guy spotting them
		// it's also for good luck

	AIModule *ai = unit->getAIModule();
	if (!ai)
	{
		// for some reason the unit had no AI routine assigned..
		unit->setAIModule(new AIModule(_save, unit, 0));
		ai = unit->getAIModule();
	}
	if (AiProbe::careful(unit))
	{
		// the bench bot: an AI module aims at the player by default, the bot's enemies are the hostiles
		// (without this it sees nobody spotting it and counts its own soldiers in a grenade's blast)
		ai->setTargetFaction(FACTION_HOSTILE);
	}
	_AIActionCounter++;
	AiProbe::counterOwn(_save, unit, _AIActionCounter);
	if (_AIActionCounter > 2)
	{
		AiProbe::tally(unit, "act.extra");
	}
	if (_AIActionCounter == 1)
	{
		_playedAggroSound = false;
		unit->setHiding(false);
		if (Options::traceAI) { Log(LOG_INFO) << "#" << unit->getId() << "--" << unit->getType(); }
	}

	BattleAction action;
	action.actor = unit;
	action.number = _AIActionCounter;
	AiProbe::beforeThink(_save, unit);
	// AI3-RETRY (bench): a walk or attack handed on that left the unit's state as it was is not handed on again in that state
	static const bool failedRetry = AiProbe::param("OXCE_AI_FAILED_RETRY", 0) != 0;
	const bool retryRule = failedRetry && unit->getFaction() != FACTION_PLAYER;
	if (retryRule)
	{
		ai->retryBegin();
	}
	unit->think(&action);

	if (action.type == BA_RETHINK)
	{
		_parentState->debug("Rethink");
		unit->think(&action);
	}

	_AIActionCounter = action.number;
	BattleItem *weapon = unit->getMainHandWeapon();
	// the careful bot picks up as the AI does when told to more actively, but only out of every enemy's sight it knows of
	const bool botArms = AiProbe::pickUp(unit);
	bool pickUpWeaponsMoreActively = unit->getPickUpWeaponsMoreActively() || botArms;
	bool weaponPickedUp = false;
	bool walkToItem = false;
	if (!weapon || !weapon->haveAnyAmmo())
	{
		if (unit->getOriginalFaction() != FACTION_PLAYER)
		{
			if ((unit->getOriginalFaction() == FACTION_HOSTILE && unit->getVisibleUnits()->empty()) || pickUpWeaponsMoreActively)
			{
				weaponPickedUp = findItem(&action, pickUpWeaponsMoreActively, walkToItem);
			}
		}
		else if (botArms && unit->getVisibleUnits()->empty())
		{
			weaponPickedUp = findBotWeapon(&action, walkToItem);
			AiProbe::tally(unit, weaponPickedUp ? "arms.take" : walkToItem ? "arms.walk" : "arms.none");
		}
	}
	if (pickUpWeaponsMoreActively && weaponPickedUp)
	{
		// you have just picked up a weapon... use it if you can!
		_parentState->debug("Re-Rethink");
		unit->getAIModule()->setWeaponPickedUp();
		unit->think(&action);
	}

	if (unit->getCharging() != 0)
	{
		if (unit->hasAggroSound() && !_playedAggroSound)
		{
			getMod()->getSoundByDepth(_save->getDepth(), unit->getRandomAggroSound())->play(-1, getMap()->getSoundAngle(unit->getPosition()));
			_playedAggroSound = true;
		}
	}
	// AI3-RETRY (bench): the action failed before in this very state - in place of the empty try, the think that followed it
	// (it may roll other dice): within the selection's actions, counted as one; banned again, or none left - the selection ends
	// (BA_NONE), as when the counter runs out. No time units, no turn, no view change.
	if (retryRule)
	{
		char why = ai->retryBanned(action);
		if (why != 0 && _AIActionCounter < AiProbe::maxActions(unit))
		{
			AiProbe::note(unit, (std::string("retry.rethink ") + why + std::to_string((int)action.type)).c_str());
			_AIActionCounter++;
			AiProbe::counterOwn(_save, unit, _AIActionCounter);
			action.number = _AIActionCounter;
			unit->think(&action);
			if (action.type == BA_RETHINK)
			{
				unit->think(&action);
			}
			_AIActionCounter = action.number;
			why = ai->retryBanned(action);
		}
		if (why != 0)
		{
			AiProbe::note(unit, (std::string("retry.end ") + why + std::to_string((int)action.type)).c_str());
			action.type = BA_NONE;
		}
	}
	AiProbe::logDecision(_save, unit, action);
	AiProbe::blockedStepDecide(_save, unit);
	if (AiProbe::knownOccupantPath())
	{
		ai->knownOccupantDecided(action);
	}
	if (AiProbe::knownOccupantPathV2())
	{
		ai->knownOccupantV2Decided(action);
	}
	if (AiProbe::patrolReuseProbe())
	{
		ai->patrolReuseDecided(action);
	}
	if (action.type == BA_WALK)
	{
		ss << "Walking to " << action.target;
		_parentState->debug(ss.str());

		auto* targetTile = _save->getTile(action.target);
		// KNOWN_OCCUPANT_PATH_V2 (bench): the walk to the point findFirePoint / setupAmbush chose keeps that branch's target blocked
		const BattleUnit *ko2 = AiProbe::knownOccupantPathV2() ? ai->knownOccupantV2Walk(action) : 0;
		if (targetTile)
		{
			if (ko2)
			{
				_save->getPathfinding()->setKnownOccupant(action.actor, ko2);
			}
			_save->getPathfinding()->calculate(action.actor, action.target, BAM_NORMAL);
			// its search again without the remembered step is the same walk's: the target stays blocked
			AiProbe::blockedStepPlan(_save, unit, action);
			if (ko2)
			{
				_save->getPathfinding()->setKnownOccupant(0, 0);
				ai->knownOccupantV2Walked(action, _save->getPathfinding()->getStartDirection() != -1, _save->getPathfinding()->takeKnownOccupantHits());
			}
		}
		if (AiProbe::knownOccupantPath())
		{
			ai->knownOccupantWalked(action, _save->getPathfinding()->getStartDirection() != -1);
		}
		AiProbe::walkPlanned(_save, unit, _save->getPathfinding()->getStartDirection() != -1, walkToItem);
		if (!walkToItem && ai->isPatrolWalk(action) && AiProbe::patrolStunReserve(_save, unit, action, _save->getPathfinding()->getStartDirection() != -1))
		{
			// PATROL_STUN_RESERVE_V1 (bench): the walk would leave the armor's stun recovery at or below zero
			// (V2 has already cut the path to its safe prefix and gets here only when no step is safe)
			_save->getPathfinding()->abortPath();
		}
		if (!walkToItem && ai->isPatrolWalk(action) && AiProbe::patrolOutOfEnergy(_save, unit, action, _save->getPathfinding()->getStartDirection() != -1))
		{
			ai->spendPatrol();
		}
		if (_save->getPathfinding()->getStartDirection() != -1)
		{
			statePushBack(new UnitWalkBState(this, action));
		}
		else if (walkToItem)
		{
			// impossible to walk to this tile, don't try to pick up an item from there for the rest of the turn
			targetTile->setDangerous(true);
		}
	}

	if (action.type == BA_SNAPSHOT || action.type == BA_AUTOSHOT || action.type == BA_AIMEDSHOT || action.type == BA_THROW || action.type == BA_HIT || action.type == BA_MINDCONTROL || action.type == BA_USE || action.type == BA_PANIC || action.type == BA_LAUNCH)
	{
		ss.clear();
		ss << "Attack type=" << action.type << " target="<< action.target << " weapon=" << action.weapon->getRules()->getType();
		_parentState->debug(ss.str());
		action.updateTU();
		if (action.type == BA_MINDCONTROL || action.type == BA_PANIC || action.type == BA_USE)
		{
			statePushBack(new PsiAttackBState(this, action));
		}
		else
		{
			statePushBack(new UnitTurnBState(this, action));
			if (action.type == BA_HIT)
			{
				statePushBack(new MeleeAttackBState(this, action));
			}
			else
			{
				statePushBack(new ProjectileFlyBState(this, action));
			}
		}
	}

	if (retryRule)
	{
		// AI3-RETRY: p - the walk found no path, s - its walk was pushed (and may stop at once), a - an attack
		ai->retryRemember(action, action.type == BA_WALK ? (_save->getPathfinding()->getStartDirection() != -1 ? 's' : 'p') : 'a');
	}
	if (action.type == BA_NONE)
	{
		if (carefulGuard(unit))
		{
			return;
		}
		_parentState->debug("Idle");
		_AIActionCounter = 0;
		if (_save->selectNextPlayerUnit(true, _AISecondMove) == 0)
		{
			if (!_save->getDebugMode())
			{
				_endTurnRequested = true;
				statePushBack(0); // end AI turn
			}
			else
			{
				_save->selectNextPlayerUnit();
				_debugPlay = true;
			}
		}
		if (_save->getSelectedUnit())
		{
			_parentState->updateSoldierInfo();
			getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
			// P0-D (clean2): the second pass begins when the selection wrapped round (the bot's turn: by index, upstream: by id)
			if (AiProbe::secondPassWrapped(_save, unit, _save->getSelectedUnit()))
			{
				_AISecondMove = true;
			}
		}
	}
}

/// N4 (L2M3): the actions a selection allows - the hostile side FOE_ACTIONS, the others as AiProbe::maxActions.
static int aiActionCap(const BattleUnit *unit)
{
	return unit && unit->getFaction() == FACTION_HOSTILE ? FOE_ACTIONS : AiProbe::maxActions(unit);
}

/**
 * Handles the processing of the AI states of a unit.
 * @param unit Pointer to a unit.
 */
void BattlescapeGame::handleAI_r2(BattleUnit *unit)
{
	std::ostringstream ss;

	AiProbe::passStartNote(_save, unit); // P0-D: the first unit of a side's turn - where its traversal began
#ifdef OXCE_AI_DEV
	AiCoverMap::update(_save); // the enemy's cover map (OXCE_AI_COVERMAP): built on the first decision, refreshed after
#endif
	if (unit->getTimeUnits() <= 5)
	{
		unit->dontReselect();
	}
	// COUNTER_FIX (clean1: always in the bench): a counter another unit left (it died, fell unconscious, lost the selection) does not carry over
	if (AiProbe::counterCheck(_save, unit, _AIActionCounter))
	{
		_AIActionCounter = 0;
	}
	if (_AIActionCounter >= aiActionCap(unit) || !unit->reselectAllowed() || unit->getTurnsSinceStunned() == 0) //stun check for restoring OXC behavior that AI does not attack after waking up even having full TU
	{
		if (carefulGuard(unit))
		{
			return;
		}
		if (_save->selectNextPlayerUnit(true, _AISecondMove) == 0)
		{
			if (!_save->getDebugMode())
			{
				_endTurnRequested = true;
				statePushBack(0); // end AI turn
			}
			else
			{
				_save->selectNextPlayerUnit();
				_debugPlay = true;
			}
		}
		if (_save->getSelectedUnit())
		{
			_parentState->updateSoldierInfo();
			getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
			// P0-D (clean2): the second pass begins when the selection wrapped round (the bot's turn: by index, upstream: by id)
			if (AiProbe::secondPassWrapped(_save, unit, _save->getSelectedUnit()))
			{
				_AISecondMove = true;
			}
		}
		_AIActionCounter = 0;
		return;
	}

	unit->setVisible(false); //Possible TODO: check number of player unit observers, then hide the unit if no one can see it. Should then be able to skip the next FOV call.

	_save->getTileEngine()->calculateFOV(unit->getPosition(), 1, false); // might need this populate _visibleUnit for a newly-created alien.
		// it might also help chryssalids realize they've zombified someone and need to move on
		// it should also hide units when they've killed the guy spotting them
		// it's also for good luck

	AIModule *ai = unit->getAIModule();
	if (!ai)
	{
		// for some reason the unit had no AI routine assigned..
		unit->setAIModule(new AIModule(_save, unit, 0));
		ai = unit->getAIModule();
	}
	if (AiProbe::careful(unit))
	{
		// the bench bot: an AI module aims at the player by default, the bot's enemies are the hostiles
		// (without this it sees nobody spotting it and counts its own soldiers in a grenade's blast)
		ai->setTargetFaction(FACTION_HOSTILE);
	}
	_AIActionCounter++;
	AiProbe::counterOwn(_save, unit, _AIActionCounter);
	if (_AIActionCounter > 2)
	{
		AiProbe::tally(unit, "act.extra");
	}
	if (_AIActionCounter == 1)
	{
		_playedAggroSound = false;
		unit->setHiding(false);
		if (Options::traceAI) { Log(LOG_INFO) << "#" << unit->getId() << "--" << unit->getType(); }
	}

	BattleAction action;
	action.actor = unit;
	action.number = _AIActionCounter;
	AiProbe::beforeThink(_save, unit);
	// AI3-RETRY (bench): a walk or attack handed on that left the unit's state as it was is not handed on again in that state
	static const bool failedRetry = AiProbe::param("OXCE_AI_FAILED_RETRY", 0) != 0;
	const bool retryRule = failedRetry && unit->getFaction() != FACTION_PLAYER;
	if (retryRule)
	{
		ai->retryBegin();
	}
	unit->think(&action);

	if (action.type == BA_RETHINK)
	{
		_parentState->debug("Rethink");
		unit->think(&action);
	}

	_AIActionCounter = action.number;
	BattleItem *weapon = unit->getMainHandWeapon();
	// the careful bot picks up as the AI does when told to more actively, but only out of every enemy's sight it knows of
	const bool botArms = AiProbe::pickUp(unit);
	bool pickUpWeaponsMoreActively = unit->getPickUpWeaponsMoreActively() || botArms;
	bool weaponPickedUp = false;
	bool walkToItem = false;
	// The think has chosen a grenade throw and already charged its priming (AI_COMBAT branch
	// of AIModule::think) - the pick-up below would replace that action (walk to the item) or spend the rest on taking an
	// item and thinking again. The throw goes first; the unit is still unarmed at its next decision and looks for a weapon then.
	const bool keepThrow = unit->getOriginalFaction() != FACTION_PLAYER
		&& action.type == BA_THROW && action.weapon && action.weapon->getRules()->isGrenadeOrProxy()
		// only where the unit would have gone looking for an item (the very condition of the branch below)
		&& ((unit->getOriginalFaction() == FACTION_HOSTILE && unit->getVisibleUnits()->empty()) || pickUpWeaponsMoreActively);
	if (!keepThrow && (!weapon || !weapon->haveAnyAmmo()))
	{
		if (unit->getOriginalFaction() != FACTION_PLAYER)
		{
			if ((unit->getOriginalFaction() == FACTION_HOSTILE && unit->getVisibleUnits()->empty()) || pickUpWeaponsMoreActively)
			{
				weaponPickedUp = findItem(&action, pickUpWeaponsMoreActively, walkToItem);
			}
		}
		else if (botArms && unit->getVisibleUnits()->empty())
		{
			weaponPickedUp = findBotWeapon(&action, walkToItem);
			AiProbe::tally(unit, weaponPickedUp ? "arms.take" : walkToItem ? "arms.walk" : "arms.none");
		}
	}
	if (pickUpWeaponsMoreActively && weaponPickedUp)
	{
		// you have just picked up a weapon... use it if you can!
		_parentState->debug("Re-Rethink");
		unit->getAIModule()->setWeaponPickedUp();
		// 096 fix: the new decision starts from the defaults of a fresh BattleAction, not from the flags of the
		// decision it replaces; a real escape (AIModule::think, AI_ESCAPE) and an ambush set their own flags again
		action.desperate = false;
		action.finalAction = false;
		action.run = false;
		action.kneel = false;
		action.finalFacing = -1;
		unit->think(&action);
	}

	if (unit->getCharging() != 0)
	{
		if (unit->hasAggroSound() && !_playedAggroSound)
		{
			getMod()->getSoundByDepth(_save->getDepth(), unit->getRandomAggroSound())->play(-1, getMap()->getSoundAngle(unit->getPosition()));
			_playedAggroSound = true;
		}
	}
	// AI3-RETRY (bench): the action failed before in this very state - in place of the empty try, the think that followed it
	// (it may roll other dice): within the selection's actions, counted as one; banned again, or none left - the selection ends
	// (BA_NONE), as when the counter runs out. No time units, no turn, no view change.
	if (retryRule)
	{
		char why = ai->retryBanned(action);
		if (why != 0 && _AIActionCounter < aiActionCap(unit))
		{
			AiProbe::note(unit, (std::string("retry.rethink ") + why + std::to_string((int)action.type)).c_str());
			_AIActionCounter++;
			AiProbe::counterOwn(_save, unit, _AIActionCounter);
			action.number = _AIActionCounter;
			unit->think(&action);
			if (action.type == BA_RETHINK)
			{
				unit->think(&action);
			}
			_AIActionCounter = action.number;
			why = ai->retryBanned(action);
		}
		if (why != 0)
		{
			AiProbe::note(unit, (std::string("retry.end ") + why + std::to_string((int)action.type)).c_str());
			action.type = BA_NONE;
		}
	}
	if (ai && ai->walkRefusedBefore(action))
	{
		action.type = BA_NONE; // R2 O1: the same walk was refused at its first step this unit-turn
	}
	AiProbe::logDecision(_save, unit, action);
	AiProbe::blockedStepDecide(_save, unit);
	if (AiProbe::knownOccupantPath())
	{
		ai->knownOccupantDecided(action);
	}
	if (AiProbe::knownOccupantPathV2())
	{
		ai->knownOccupantV2Decided(action);
	}
	if (AiProbe::patrolReuseProbe())
	{
		ai->patrolReuseDecided(action);
	}
	if (action.type == BA_WALK)
	{
		ss << "Walking to " << action.target;
		_parentState->debug(ss.str());

		auto* targetTile = _save->getTile(action.target);
		// KNOWN_OCCUPANT_PATH_V2 (bench): the walk to the point findFirePoint / setupAmbush chose keeps that branch's target blocked
		const BattleUnit *ko2 = AiProbe::knownOccupantPathV2() ? ai->knownOccupantV2Walk(action) : 0;
		if (targetTile)
		{
			if (ko2)
			{
				_save->getPathfinding()->setKnownOccupant(action.actor, ko2);
			}
			// L3 (085): the path is found in the movement the decision chose (a run for a running escape or charge), as
			// UnitWalkBState will charge its steps; BAM_NORMAL for a walk, as before
			_save->getPathfinding()->calculate(action.actor, action.target, action.getMoveType());
			// its search again without the remembered step is the same walk's: the target stays blocked
			AiProbe::blockedStepPlan(_save, unit, action);
			if (ko2)
			{
				_save->getPathfinding()->setKnownOccupant(0, 0);
				ai->knownOccupantV2Walked(action, _save->getPathfinding()->getStartDirection() != -1, _save->getPathfinding()->takeKnownOccupantHits());
			}
		}
		if (AiProbe::knownOccupantPath())
		{
			ai->knownOccupantWalked(action, _save->getPathfinding()->getStartDirection() != -1);
		}
		AiProbe::walkPlanned(_save, unit, _save->getPathfinding()->getStartDirection() != -1, walkToItem);
		if (!walkToItem && ai->isPatrolWalk(action) && AiProbe::patrolStunReserve(_save, unit, action, _save->getPathfinding()->getStartDirection() != -1))
		{
			// PATROL_STUN_RESERVE_V1 (bench): the walk would leave the armor's stun recovery at or below zero
			// (V2 has already cut the path to its safe prefix and gets here only when no step is safe)
			_save->getPathfinding()->abortPath();
		}
		if (!walkToItem && ai->isPatrolWalk(action) && (ai->patrolNoEnergyStep(action, _save->getPathfinding()->getStartDirection() != -1)
			|| ai->patrolReserveStep(action, _save->getPathfinding()->getStartDirection() != -1) // step 3 (L2S3): by the reserve
			|| AiProbe::patrolOutOfEnergy(_save, unit, action, _save->getPathfinding()->getStartDirection() != -1)))
		{
			ai->spendPatrol();
		}
		if (!walkToItem)
		{
			ai->noteWalkRefused(action, _save->getPathfinding()->getStartDirection() != -1); // R2 O1
		}
		if (_save->getPathfinding()->getStartDirection() != -1)
		{
			statePushBack(new UnitWalkBState(this, action));
		}
		else if (walkToItem)
		{
			// impossible to walk to this tile, don't try to pick up an item from there for the rest of the turn
			itemTileGiveUp(_save, targetTile);
		}
	}

	if (action.type == BA_SNAPSHOT || action.type == BA_AUTOSHOT || action.type == BA_AIMEDSHOT || action.type == BA_THROW || action.type == BA_HIT || action.type == BA_MINDCONTROL || action.type == BA_USE || action.type == BA_PANIC || action.type == BA_LAUNCH)
	{
		ss.clear();
		ss << "Attack type=" << action.type << " target="<< action.target << " weapon=" << action.weapon->getRules()->getType();
		_parentState->debug(ss.str());
		action.updateTU();
		if (action.type == BA_MINDCONTROL || action.type == BA_PANIC || action.type == BA_USE)
		{
			statePushBack(new PsiAttackBState(this, action));
		}
		else
		{
			statePushBack(new UnitTurnBState(this, action));
			if (action.type == BA_HIT)
			{
				statePushBack(new MeleeAttackBState(this, action));
			}
			else
			{
				statePushBack(new ProjectileFlyBState(this, action));
			}
		}
	}

	// step 3 B3 (L2S3): the enemy ambusher's turn on its own tile (AIModule::ambushTurn checked that the whole turn and the reaction
	// snapshot after it are paid) - pushed as carefulGuard turns the bot; the unit's selection ends, as at the end of an ambush walk
	if (action.type == BA_TURN && unit->getFaction() == FACTION_HOSTILE)
	{
		statePushBack(new UnitTurnBState(this, action));
		if (!ai->medicTurn())
		{
			unit->dontReselect();
		}
		// H10 (L2M1): the medic's turn keeps the selection - it binds the comrade in front at its next decision
		return;
	}
	if (retryRule)
	{
		// AI3-RETRY: p - the walk found no path, s - its walk was pushed (and may stop at once), a - an attack
		ai->retryRemember(action, action.type == BA_WALK ? (_save->getPathfinding()->getStartDirection() != -1 ? 's' : 'p') : 'a');
	}
	if (action.type == BA_NONE)
	{
		if (carefulGuard(unit))
		{
			return;
		}
		_parentState->debug("Idle");
		_AIActionCounter = 0;
		if (_save->selectNextPlayerUnit(true, _AISecondMove) == 0)
		{
			if (!_save->getDebugMode())
			{
				_endTurnRequested = true;
				statePushBack(0); // end AI turn
			}
			else
			{
				_save->selectNextPlayerUnit();
				_debugPlay = true;
			}
		}
		if (_save->getSelectedUnit())
		{
			_parentState->updateSoldierInfo();
			getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
			// P0-D (clean2): the second pass begins when the selection wrapped round (the bot's turn: by index, upstream: by id)
			if (AiProbe::secondPassWrapped(_save, unit, _save->getSelectedUnit()))
			{
				_AISecondMove = true;
			}
		}
	}
}

/**
 * Toggles the Kneel/Standup status of the unit.
 * @param bu Pointer to a unit.
 * @return If the action succeeded.
 */
bool BattlescapeGame::kneel(BattleUnit *bu)
{
	int tu = bu->getKneelChangeCost();
	if (bu->getArmor()->allowsKneeling(bu->getType() == "SOLDIER") && !bu->isFloating() && ((!bu->isKneeled() && _save->getKneelReserved()) || checkReservedTU(bu, tu, 0)))
	{
		BattleAction kneel;
		kneel.type = BA_KNEEL;
		kneel.actor = bu;
		kneel.Time = tu;
		if (kneel.spendTU())
		{
			bu->kneel(!bu->isKneeled());
			// kneeling or standing up can reveal new terrain or units. I guess.
			getTileEngine()->calculateFOV(bu->getPosition(), 1, false); //Update unit FOV for everyone through this position, skip tiles.
			_parentState->updateSoldierInfo(); //This also updates the tile FOV of the unit, hence why it's skipped above.
			getTileEngine()->checkReactionFire(bu, kneel);
			return true;
		}
		else
		{
			_parentState->warning("STR_NOT_ENOUGH_TIME_UNITS");
		}
	}
	return false;
}

/**
 * Ends the turn.
 */
void BattlescapeGame::endTurn()
{
	AiProbe::sideEnds(_save);
	_debugPlay = _save->getDebugMode() && _parentState->getGame()->isCtrlPressed() && (_save->getSide() != FACTION_NEUTRAL);
	_currentAction.type = BA_NONE;
	_currentAction.skillRules = nullptr;
	getMap()->getWaypoints()->clear();
	_currentAction.waypoints.clear();
	_parentState->showLaunchButton(false);
	_currentAction.targeting = false;
	_AISecondMove = false;

	if (_triggerProcessed.tryRun())
	{
		if (_save->getTileEngine()->closeUfoDoors() && Mod::SLIDING_DOOR_CLOSE != -1)
		{
			getMod()->getSoundByDepth(_save->getDepth(), Mod::SLIDING_DOOR_CLOSE)->play(); // ufo door closed
		}

		// if all grenades explode we remove items that expire on that turn too.
		std::vector<std::tuple<BattleItem*, ExplosionBState*>> forRemoval;
		bool exploded = false;

		// check for hot grenades on the ground
		if (_save->getSide() != FACTION_NEUTRAL && !_save->isPreview())
		{
			for (BattleItem *item : *_save->getItems())
			{
				if (item->isOwnerIgnored())
				{
					continue;
				}

				const RuleItem *rule = item->getRules();
				const Tile *tile = item->getTile();
				BattleUnit *unit = item->getOwner();
				if (!tile && unit && item->getFuseTimer() != -1 && !_allEnemiesNeutralized)
				{
					int explodeAnyway = rule->getExplodeInventory(getMod());
					if (explodeAnyway >= 2 || (explodeAnyway == 1 && item->getSlot() && item->getSlot()->getType() != INV_HAND))
					{
						tile = unit->getTile();
					}
				}
				if (tile)
				{
					if (item->fuseTimeEvent())
					{
						if (rule->getBattleType() == BT_GRENADE) // it's a grenade to explode now
						{
							Position p = tile->getPosition().toVoxel() + Position(8, 8, -tile->getTerrainLevel() + (unit ? unit->getHeight() / 2 : 0));
							// a raised tile of the top level (rock, crate) lifts the centre above the map: keep it on the topmost voxel
							p.z = std::min<int>(p.z, _save->getMapSizeZ() * Position::TileZ - 1);
							forRemoval.push_back(std::tuple(nullptr, new ExplosionBState(this, p, BattleActionAttack::GetBeforeShoot(BA_TRIGGER_TIMED_GRENADE, unit, item))));
							exploded = true;
						}
						else
						{
							forRemoval.push_back(std::tuple(item, nullptr));
						}
					}
				}
			}
			for (auto& p : forRemoval)
			{
				BattleItem* item = std::get<BattleItem*>(p);
				ExplosionBState* expl = std::get<ExplosionBState*>(p);
				if (expl)
				{
					statePushNext(expl);
				}
				else if (item->isSpecialWeapon())
				{
					// we can't remove special weapons, disable the fuse at least
					item->setFuseTimer(-1);
				}
				else
				{
					_save->removeItem(item);
				}
			}
			if (exploded)
			{
				statePushBack(0);
				return;
			}
		}
	}

	// check for terrain explosions
	Tile *t = _save->getTileEngine()->checkForTerrainExplosions();
	if (t)
	{
		Position p = t->getPosition().toVoxel();
		statePushNext(new ExplosionBState(this, p, BattleActionAttack{ }, t));
		statePushBack(0);
		return;
	}

	if (_endTurnProcessed.tryRun())
	{
		if (_save->getSide() != FACTION_NEUTRAL)
		{
			for (BattleItem *item : *_save->getItems())
			{
				if (item->isOwnerIgnored())
				{
					continue;
				}
				item->fuseEndTurnUpdate();
			}
		}


		_save->endTurn();
		// fire may have burnt supports: the building collapse pilot (off by default)
		CollapsePilot::settle(this, "end turn");
		t = _save->getTileEngine()->checkForTerrainExplosions();
		if (t)
		{
			Position p = t->getPosition().toVoxel();
			statePushNext(new ExplosionBState(this, p, BattleActionAttack{ }, t));
			statePushBack(0);
			return;
		}
	}

	_triggerProcessed.reset();
	_endTurnProcessed.reset();

	if (_save->getSide() == FACTION_PLAYER)
	{
		setupCursor();
	}
	else
	{
		getMap()->setCursorType(CT_NONE);
	}

	checkForCasualties(nullptr, BattleActionAttack{ }, false, false);

	// fires could have been started, stopped or smoke could reveal/conceal units.
	_save->getTileEngine()->calculateLighting(LL_FIRE, TileEngine::invalid, 0, true);
	_save->getTileEngine()->recalculateFOV();

	// Calculate values
	BattlescapeTally tally = _save->getBattleGame()->tallyUnits();

	// if all units from either faction are killed - the mission is over.
	if (_save->allObjectivesDestroyed() && _save->getObjectiveType() == MUST_DESTROY)
	{
		_parentState->finishBattle(false, tally.liveSoldiers);
		return;
	}
	if (_save->getTurnLimit() > 0 && _save->getTurn() > _save->getTurnLimit())
	{
		switch (_save->getChronoTrigger())
		{
		case FORCE_ABORT:
			_save->setAborted(true);
			_parentState->finishBattle(true, tally.inExit);
			return;
		case FORCE_WIN:
		case FORCE_WIN_SURRENDER:
			_parentState->finishBattle(false, tally.liveSoldiers);
			return;
		case FORCE_LOSE:
		default:
			// force mission failure
			_save->setAborted(true);
			_parentState->finishBattle(false, 0);
			return;
		}
	}

	if (tally.liveAliens > 0 && tally.liveSoldiers > 0)
	{
		showInfoBoxQueue();

		_parentState->updateSoldierInfo();

		if (playableUnitSelected())
		{
			getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
			setupCursor();
		}
	}

	// "escort the VIPs" missions don't end when all aliens are neutralized
	// objective type MUST_DESTROY was already handled above
	bool killingAllAliensIsNotEnough = (_save->getVIPSurvivalPercentage() > 0 && _save->getVIPEscapeType() != ESCAPE_NONE);

	bool battleComplete = (!killingAllAliensIsNotEnough && tally.liveAliens == 0) || tally.liveSoldiers == 0;

	if ((_save->getSide() != FACTION_NEUTRAL || battleComplete)
		&& _endTurnRequested)
	{
		_parentState->getGame()->pushState(new NextTurnState(_save, _parentState));
	}
	_endTurnRequested = false;
}


/**
 * Checks for casualties and adjusts morale accordingly.
 * @param damageType Need to know this, for a HE explosion there is an instant death.
 * @param attack This is needed for credits for the kill.
 * @param hiddenExplosion Set to true for the explosions of UFO Power sources at start of battlescape.
 * @param terrainExplosion Set to true for the explosions of terrain.
 */
void BattlescapeGame::checkForCasualties(const RuleDamageType *damageType, BattleActionAttack attack, bool hiddenExplosion, bool terrainExplosion)
{
	BattleUnit* origMurderer = attack.attacker;
	// If the victim was killed by the murderer's death explosion, fetch who killed the murderer and make HIM the murderer!
	if (origMurderer && (origMurderer->getSpecialAbility() == SPECAB_EXPLODEONDEATH || origMurderer->getSpecialAbility() == SPECAB_BURN_AND_EXPLODE)
		&& origMurderer->getStatus() == STATUS_DEAD && origMurderer->getMurdererId() != 0)
	{
		for (auto* bu : *_save->getUnits())
		{
			if (bu->getId() == origMurderer->getMurdererId())
			{
				origMurderer = bu;
				break;
			}
		}
	}

	// Fetch the murder weapon
	std::string tempWeapon = "STR_WEAPON_UNKNOWN", tempAmmo = "STR_WEAPON_UNKNOWN";
	if (origMurderer)
	{
		if (attack.weapon_item)
		{
			tempWeapon = attack.weapon_item->getRules()->getName();
		}
		if (attack.damage_item)
		{
			// If the secondary melee data is used, represent this by setting the ammo to "__GUNBUTT".
			// Note: BT_MELEE items use their normal attack data rather than 'melee' data. So their 'ammo' should be the weapon itself.
			// (The following condition should match what is used in ExplosionBState::init to choose the damage power and type.)
			if (attack.type == BA_HIT && attack.damage_item->getRules()->getBattleType() != BT_MELEE)
			{
				tempAmmo = "__GUNBUTT";
			}
			else
			{
				tempAmmo = attack.damage_item->getRules()->getName();
			}
		}
	}

	for (auto* victim : *_save->getUnits())
	{
		if (victim->isIgnored()) continue;
		BattleUnit *murderer = origMurderer;

		BattleUnitKills killStat;
		killStat.mission = _parentState->getGame()->getSavedGame()->getMissionStatistics()->size();
		killStat.setTurn(_save->getTurn(), _save->getSide());
		killStat.setUnitStats(victim);
		killStat.faction = victim->getOriginalFaction();
		killStat.side = victim->getFatalShotSide();
		killStat.bodypart = victim->getFatalShotBodyPart();
		killStat.id = victim->getId();
		killStat.weapon = tempWeapon;
		killStat.weaponAmmo = tempAmmo;

		// Determine murder type
		if (victim->getStatus() != STATUS_DEAD)
		{
			if (victim->getHealth() <= 0)
			{
				killStat.status = STATUS_DEAD;
			}
			else if (victim->getStunlevel() >= victim->getHealth() && victim->getStatus() != STATUS_UNCONSCIOUS)
			{
				killStat.status = STATUS_UNCONSCIOUS;
			}
		}

		// Assume that, in absence of a murderer and an explosion, the laster unit to hit the victim is the murderer.
		// Possible causes of death: bleed out, fire.
		// Possible causes of unconsciousness: wounds, smoke.
		// Assumption : The last person to hit the victim is the murderer.
		if (!murderer && !terrainExplosion)
		{
			for (auto* bu : *_save->getUnits())
			{
				if (bu->getId() == victim->getMurdererId())
				{
					murderer = bu;
					killStat.weapon = victim->getMurdererWeapon();
					killStat.weaponAmmo = victim->getMurdererWeaponAmmo();
					break;
				}
			}
		}

		if (killStat.status == STATUS_DEAD || killStat.status == STATUS_UNCONSCIOUS)
		{
			// Turn damage can credit the last shooter in the diary. Keep that credit out of the feed.
			// The initial check on loading a battle can still recover a direct hit from the save.
			const auto *attacker = hiddenExplosion && !terrainExplosion ? murderer : origMurderer;
			const auto &weapon = killStat.weapon == "STR_WEAPON_UNKNOWN" ? killStat.weaponAmmo : killStat.weapon;
			if (terrainExplosion && !attacker && killStat.status == STATUS_DEAD && victim->getDeathCause() == DeathCause::None)
			{
				victim->setDeathCause(DeathCause::Explosion);
			}
			_parentState->recordCasualty(attacker, *victim, weapon, killStat.status == STATUS_UNCONSCIOUS);
			AiProbe::logCasualty(_save, victim, murderer, killStat.weapon, killStat.status == STATUS_DEAD, (int)killStat.side, terrainExplosion);
		}

		if (murderer && killStat.status != STATUS_IGNORE_ME)
		{
			if (murderer->getFaction() == FACTION_PLAYER && murderer->getOriginalFaction() != FACTION_PLAYER)
			{
				// This must be a mind controlled unit. Find out who mind controlled him and award the kill to that unit.
				for (auto* bu : *_save->getUnits())
				{
					if (bu->getId() == murderer->getMindControllerId() && bu->getGeoscapeSoldier())
					{
						if (!victim->isCosmetic())
						{
							bu->getStatistics()->kills.push_back(new BattleUnitKills(killStat));
							if (killStat.status == STATUS_DEAD)
							{
								bu->addKillCount();
							}
							if (victim->getFaction() == FACTION_HOSTILE)
							{
								bu->getStatistics()->slaveKills++;
							}
						}
						victim->setMurdererId(bu->getId());
						break;
					}
				}
			}
			else if (!murderer->getStatistics()->duplicateEntry(killStat.status, victim->getId()))
			{
				if (!victim->isCosmetic())
				{
					murderer->getStatistics()->kills.push_back(new BattleUnitKills(killStat));
				}
				victim->setMurdererId(murderer->getId());
			}
		}

		bool noSound = false;
		if (victim->getStatus() != STATUS_DEAD)
		{
			if (victim->getHealth() <= 0)
			{
				int moraleLossModifierWhenKilled = _save->getMoraleLossModifierWhenKilled(victim);

				if (murderer)
				{
					murderer->addKillCount();
					victim->killedBy(murderer->getFaction());
					int modifier = murderer->getFaction() == FACTION_PLAYER ? _save->getFactionMoraleModifier(true) : 100;

					// if there is a known murderer, he will get a morale bonus if he is of a different faction (what with neutral?)
					if ((victim->getOriginalFaction() == FACTION_PLAYER && murderer->getFaction() == FACTION_HOSTILE) ||
						(victim->getOriginalFaction() == FACTION_HOSTILE && murderer->getFaction() == FACTION_PLAYER))
					{
						murderer->moraleChange(20 * modifier / 100);
					}
					// murderer will get a penalty with friendly fire
					if (victim->getOriginalFaction() == murderer->getOriginalFaction())
					{
						// morale loss by friendly fire
						murderer->moraleChange(-(2000 * moraleLossModifierWhenKilled / modifier / 100));
					}
					if (victim->getOriginalFaction() == FACTION_NEUTRAL)
					{
						if (murderer->getOriginalFaction() == FACTION_PLAYER)
						{
							// morale loss by xcom killing civilians
							murderer->moraleChange(-(1000 * moraleLossModifierWhenKilled / modifier / 100));
						}
						else
						{
							murderer->moraleChange(10);
						}
					}
				}

				if (victim->getFaction() != FACTION_NEUTRAL)
				{
					int modifier = _save->getUnitMoraleModifier(victim);
					int loserMod =  _save->getFactionMoraleModifier(victim->getOriginalFaction() != FACTION_HOSTILE);
					int winnerMod = _save->getFactionMoraleModifier(victim->getOriginalFaction() == FACTION_HOSTILE);
					bool killRevealTried = false; // AI2-H FAIR KNOWLEDGE h6: one gate call per kill, not one per member of the losing squad
					for (auto* bu : *_save->getUnits())
					{
						if (!bu->isOut())
						{
							// the losing squad all get a morale loss
							if (bu->getOriginalFaction() == victim->getOriginalFaction())
							{
								// morale loss by losing a team member (not counting mind-controlled units)
								int bravery = bu->reduceByBravery(10);
								bu->moraleChange(-(modifier * moraleLossModifierWhenKilled * 200 * bravery / loserMod / 100 / 100));

								if (victim->getFaction() == FACTION_HOSTILE && murderer)
								{
									murderer->setTurnsSinceSpotted(0);
									if (murderer->getFaction() != FACTION_HOSTILE && !killRevealTried)
									{
										// AI2-H FAIR KNOWLEDGE h6: the kill credits the murderer (attribution kept as is) but is no proof of where it
										// stands now - the gate writes the place only while the hostile side sees it (a = attack type, b = murderer
										// source: 0 the attacker of this attack, 1 the killer of a unit whose death blast did it, 2 the last unit to hit the victim)
										killRevealTried = true;
										murderer->updateHonestKnownPosition(FACTION_HOSTILE, _save, BattleUnit::AI_REVEAL_KILLER_SEEN, victim, (int)attack.type,
											murderer == attack.attacker ? 0 : (murderer == origMurderer ? 1 : 2));
									}
								}
							}
							// the winning squad all get a morale increase
							else
							{
								bu->moraleChange(10 * winnerMod / 100);
							}
						}
					}
				}
				if (damageType)
				{
					statePushNext(new UnitDieBState(this, victim, damageType, noSound));
				}
				else
				{
					if (hiddenExplosion)
					{
						// this is instant death from UFO power sources, without screaming sounds
						noSound = true;
						statePushNext(new UnitDieBState(this, victim, getMod()->getDamageType(DT_HE), noSound));
					}
					else
					{
						if (terrainExplosion)
						{
							// terrain explosion
							statePushNext(new UnitDieBState(this, victim, getMod()->getDamageType(DT_HE), noSound));
						}
						else
						{
							// no murderer, and no terrain explosion, must be fatal wounds
							statePushNext(new UnitDieBState(this, victim, getMod()->getDamageType(DT_NONE), noSound));  // DT_NONE = STR_HAS_DIED_FROM_A_FATAL_WOUND
						}
					}
				}
				// one of our own died, record the murderer instead of the victim
				if (victim->getGeoscapeSoldier())
				{
					victim->getStatistics()->KIA = true;
					BattleUnitKills *deathStat = new BattleUnitKills(killStat);
					if (murderer)
					{
						deathStat->setUnitStats(murderer);
						deathStat->faction = murderer->getOriginalFaction();
					}
					_parentState->getGame()->getSavedGame()->killSoldier(false, victim->getGeoscapeSoldier(), deathStat);
				}
			}
			else if (victim->getStunlevel() >= victim->getHealth() && victim->getStatus() != STATUS_UNCONSCIOUS)
			{
				// morale change when an enemy is stunned (only for the first time!)
				if (getMod()->getStunningImprovesMorale() && murderer && !victim->getStatistics()->wasUnconcious)
				{
					if ((victim->getOriginalFaction() == FACTION_PLAYER && murderer->getFaction() == FACTION_HOSTILE) ||
						(victim->getOriginalFaction() == FACTION_HOSTILE && murderer->getFaction() == FACTION_PLAYER))
					{
						// the murderer gets a morale bonus if he is of a different faction (excluding neutrals)
						murderer->moraleChange(20);

						for (auto* winner : *_save->getUnits())
						{
							if (!winner->isOut() && winner->getOriginalFaction() == murderer->getOriginalFaction())
							{
								// the winning squad gets a morale increase (the losing squad is NOT affected)
								winner->moraleChange(10);
							}
						}
					}
				}

				victim->getStatistics()->wasUnconcious = true;
				noSound = true;
				statePushNext(new UnitDieBState(this, victim, getMod()->getDamageType(DT_NONE), noSound)); // no damage type used there
			}
			else
			{
				// piggyback of cleanup after script that change move type
				if (victim->haveNoFloorBelow() && victim->getMovementType() != MT_FLY)
				{
					_save->addFallingUnit(victim);
				}
			}
		}
	}

	BattleUnit *bu = _save->getSelectedUnit();
	if (_save->getSide() == FACTION_PLAYER)
	{
		_parentState->resetUiButton();

		if (bu && !bu->isOut())
		{
			_parentState->updateUiButton(bu);
		}
	}
}

/**
 * Shows the infoboxes in the queue (if any).
 */
void BattlescapeGame::showInfoBoxQueue()
{
	for (auto* infoboxOKState : _infoboxQueue)
	{
		_parentState->getGame()->pushState(infoboxOKState);
	}

	_infoboxQueue.clear();
}

/**
 * Sets up a mission complete notification.
 */
void BattlescapeGame::missionComplete()
{
	Game *game = _parentState->getGame();
	if (game->getMod()->getDeployment(_save->getMissionType()))
	{
		std::string missionComplete = game->getMod()->getDeployment(_save->getMissionType())->getObjectivePopup();
		if (!missionComplete.empty())
		{
			_infoboxQueue.push_back(new InfoboxOKState(game->getLanguage()->getString(missionComplete)));
		}
	}
}

/**
 * Handles the result of non target actions, like priming a grenade.
 */
void BattlescapeGame::handleNonTargetAction()
{
	if (!_currentAction.targeting)
	{
		std::string error;
		_currentAction.cameraPosition = Position(0,0,-1);
		if (!_currentAction.result.empty())
		{
			_parentState->warning(_currentAction.result);
			_currentAction.result = "";
		}
		else if (_currentAction.type == BA_PRIME && _currentAction.value > -1)
		{
			if (_currentAction.spendTU(&error))
			{
				_parentState->warning(_currentAction.weapon->getRules()->getPrimeActionMessage());
				_currentAction.weapon->setFuseTimer(_currentAction.value);
				playSound(_currentAction.weapon->getRules()->getPrimeSound()); // prime sound
				_save->getTileEngine()->calculateLighting(LL_UNITS, _currentAction.actor->getPosition());
				_save->getTileEngine()->calculateFOV(_currentAction.actor->getPosition(), _currentAction.weapon->getVisibilityUpdateRange(), false);
			}
			else
			{
				_parentState->warning(error);
			}
		}
		else if (_currentAction.type == BA_UNPRIME)
		{
			if (_currentAction.spendTU(&error))
			{
				_parentState->warning(_currentAction.weapon->getRules()->getUnprimeActionMessage());
				_currentAction.weapon->setFuseTimer(-1);
				playSound(_currentAction.weapon->getRules()->getUnprimeSound()); // unprime sound
				_save->getTileEngine()->calculateLighting(LL_UNITS, _currentAction.actor->getPosition());
				_save->getTileEngine()->calculateFOV(_currentAction.actor->getPosition(), _currentAction.weapon->getVisibilityUpdateRange(), false);
			}
			else
			{
				_parentState->warning(error);
			}
		}
		else if (_currentAction.type == BA_USE)
		{
			getTileEngine()->updateGameStateAfterScript(BattleActionAttack::GetBeforeShoot(_currentAction), TileEngine::invalid);
		}
		else if (_currentAction.type == BA_HIT)
		{
			if (_currentAction.haveTU(&error))
			{
				statePushBack(new MeleeAttackBState(this, _currentAction));
			}
			else
			{
				_parentState->warning(error);
			}
		}
		if (_currentAction.type != BA_HIT) // don't clear the action type if we're meleeing, let the melee action state take care of that
		{
			_currentAction.type = BA_NONE;
		}
		_parentState->updateSoldierInfo();
	}

	setupCursor();
}

/**
 * Sets the cursor according to the selected action.
 */
void BattlescapeGame::setupCursor()
{
	if (_currentAction.targeting)
	{
		if (_currentAction.type == BA_THROW)
		{
			getMap()->setCursorType(CT_THROW);
		}
		else if (_currentAction.type == BA_MINDCONTROL || _currentAction.type == BA_PANIC || _currentAction.type == BA_USE)
		{
			getMap()->setCursorType(CT_PSI);
		}
		else if (_currentAction.type == BA_LAUNCH)
		{
			getMap()->setCursorType(CT_WAYPOINT);
		}
		else
		{
			getMap()->setCursorType(CT_AIM);
		}
	}
	else if (_currentAction.type != BA_HIT)
	{
		_currentAction.actor = _save->getSelectedUnit();
		if (_currentAction.actor)
		{
			getMap()->setCursorType(CT_NORMAL, _currentAction.actor->getArmor()->getSize());
		}
		else
		{
			getMap()->setCursorType(CT_NORMAL);
		}
	}
}

/**
 * Determines whether a playable unit is selected. Normally only player side units can be selected, but in debug mode one can play with aliens too :)
 * Is used to see if stats can be displayed.
 * @return Whether a playable unit is selected.
 */
bool BattlescapeGame::playableUnitSelected() const
{
	return _save->getSelectedUnit() != 0 && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode());
}

/**
 * Gives time slice to the front state.
 */
void BattlescapeGame::handleState()
{
	if (!_states.empty())
	{
		// end turn request?
		if (_states.front() == 0)
		{
			_states.pop_front();
			endTurn();
			return;
		}
		else
		{
			_states.front()->think();
		}
		getMap()->invalidate(); // redraw map
	}
}

/**
 * Pushes a state to the front of the queue and starts it.
 * @param bs Battlestate.
 */
void BattlescapeGame::statePushFront(BattleState *bs)
{
	_states.push_front(bs);
	bs->init();
}

/**
 * Pushes a state as the next state after the current one.
 * @param bs Battlestate.
 */
void BattlescapeGame::statePushNext(BattleState *bs)
{
	if (_states.empty())
	{
		_states.push_front(bs);
		bs->init();
	}
	else
	{
		_states.insert(++_states.begin(), bs);
	}

}

/**
 * Pushes a state to the back.
 * @param bs Battlestate.
 */
void BattlescapeGame::statePushBack(BattleState *bs)
{
	if (_states.empty())
	{
		_states.push_front(bs);
		// end turn request?
		if (_states.front() == 0)
		{
			_states.pop_front();
			endTurn();
			return;
		}
		else
		{
			bs->init();
		}
	}
	else
	{
		_states.push_back(bs);
	}
}

/**
 * Removes the current state.
 *
 * This is a very important function. It is called by a BattleState (walking, projectile is flying, explosions,...) at the moment this state has finished its action.
 * Here we check the result of that action and do all the aftermath.
 * The state is popped off the list.
 */
void BattlescapeGame::popState()
{
	if (Options::traceAI)
	{
		Log(LOG_INFO) << "BattlescapeGame::popState() #" << _AIActionCounter << " with " << (_save->getSelectedUnit() ? _save->getSelectedUnit()->getTimeUnits() : -9999) << " TU";
	}
	bool actionFailed = false;

	if (_states.empty()) return;

	auto* first = _states.front();
	BattleAction action = first->getAction();

	if (action.actor && !action.result.empty() && action.actor->getFaction() == FACTION_PLAYER
		&& _playerPanicHandled && (_save->getSide() == FACTION_PLAYER || _debugPlay))
	{
		_parentState->warning(action.result);
		actionFailed = true;
	}
	_deleted.push_back(first);
	_states.pop_front();
	first->deinit();

	// handle the end of this unit's actions
	if (action.actor && noActionsPending(action.actor))
	{
		if (action.actor->getFaction() == FACTION_PLAYER)
		{
			if (_save->getSide() == FACTION_PLAYER)
			{
				// after throwing the cursor returns to default cursor, after shooting it stays in targeting mode and the player can shoot again in the same mode (autoshot,snap,aimed)
				if ((action.type == BA_THROW || action.type == BA_LAUNCH) && !actionFailed)
				{
					// clean up the waypoints
					if (action.type == BA_LAUNCH)
					{
						_currentAction.waypoints.clear();
					}

					cancelCurrentAction(true);
				}
				_parentState->getGame()->getCursor()->setVisible(true);
				setupCursor();
			}
		}
		else
		{
			if (_save->getSide() != FACTION_PLAYER && !_debugPlay)
			{
				// AI does three things per unit, before switching to the next, or it got killed before doing the second thing
				// (N4, R2: the hostile side's window is FOE_ACTIONS long)
				if (_AIActionCounter > (AiProbe::r2Foe(_save->getSelectedUnit()) ? FOE_ACTIONS : 2) || _save->getSelectedUnit() == 0 || _save->getSelectedUnit()->isOut())
				{
					_AIActionCounter = 0;
					if (_states.empty() && _save->selectNextPlayerUnit(true) == 0)
					{
						if (!_save->getDebugMode())
						{
							_endTurnRequested = true;
							statePushBack(0); // end AI turn
						}
						else
						{
							_save->selectNextPlayerUnit();
							_debugPlay = true;
						}
					}
					if (_save->getSelectedUnit())
					{
						getMap()->getCamera()->focusOn(_save->getSelectedUnit()->getPosition());
					}
				}
			}
			else if (_debugPlay)
			{
				_parentState->getGame()->getCursor()->setVisible(true);
				setupCursor();
			}
		}
	}

	if (!_states.empty())
	{
		// end turn request?
		if (_states.front() == 0)
		{
			while (!_states.empty())
			{
				if (_states.front() == 0)
					_states.pop_front();
				else
					break;
			}
			if (_states.empty())
			{
				endTurn();
				return;
			}
			else
			{
				_states.push_back(0);
			}
		}
		// init the next state in queue
		_states.front()->init();
	}

	// the currently selected unit died or became unconscious or disappeared inexplicably
	if (_save->getSelectedUnit() == 0 || _save->getSelectedUnit()->isOut())
	{
		cancelCurrentAction();
		getMap()->setCursorType(CT_NORMAL, 1);
		_parentState->getGame()->getCursor()->setVisible(true);
		if (_save->getSide() == FACTION_PLAYER)
			_save->setSelectedUnit(0);
		else
			_save->selectNextPlayerUnit(true, true);
	}
	_parentState->updateSoldierInfo();
}

/**
 * Determines whether there are any actions pending for the given unit.
 * @param bu BattleUnit.
 * @return True if there are no actions pending.
 */
bool BattlescapeGame::noActionsPending(BattleUnit *bu)
{
	if (_states.empty()) return true;

	for (auto* battleState : _states)
	{
		if (battleState != 0 && battleState->getAction().actor == bu)
			return false;
	}

	return true;
}

/**
 * Sets the timer interval for think() calls of the state.
 * @param interval An interval in ms.
 */
void BattlescapeGame::setStateInterval(Uint32 interval)
{
	_parentState->setStateInterval(interval);
}


/**
 * Checks against reserved time units and energy units.
 * @param bu Pointer to the unit.
 * @param tu Number of time units to check.
 * @param energy Number of energy units to check.
 * @param justChecking True to suppress error messages, false otherwise.
 * @return bool Whether or not we got enough time units.
 */
bool BattlescapeGame::checkReservedTU(BattleUnit *bu, int tu, int energy, bool justChecking)
{
	if (AiProbe::r2Foe(bu))
	{
		return checkReservedTU_r2(bu, tu, energy, justChecking);
	}
	BattleActionCost cost;
	cost.actor = bu;
	cost.type = _save->getTUReserved(); // avoid changing _tuReserved in this method
	cost.weapon = bu->getMainHandWeapon(false); // check TUs against slowest weapon if we have two weapons

	if (_save->getSide() != bu->getFaction() || _save->getSide() == FACTION_NEUTRAL)
	{
		return tu <= bu->getTimeUnits();
	}

	if (_save->getSide() == FACTION_HOSTILE && !_debugPlay) // aliens reserve TUs as a percentage rather than just enough for a single action.
	{
		AIModule *ai = bu->getAIModule();
		if (ai)
		{
			cost.type = ai->getReserveMode();
		}
		if (cost.type != BA_NONE && reserveAffordableMode() >= 1)
		{
			cost.type = reserveAffordable(bu, cost.type, cost.weapon, tu, energy, justChecking);
		}
		cost.updateTU();
		cost.Energy += energy;
		cost.Time = tu; //override original
		switch (cost.type)
		{
		case BA_SNAPSHOT: cost.Time += (bu->getBaseStats()->tu / 3); break; // 33%
		case BA_AUTOSHOT: cost.Time += ((bu->getBaseStats()->tu / 5)*2); break; // 40%
		case BA_AIMEDSHOT: cost.Time += (bu->getBaseStats()->tu / 2); break; // 50%
		default: break;
		}
		return cost.Time <= 0 || cost.haveTU();
	}

	cost.updateTU();
	// if the weapon has no autoshot, reserve TUs for snapshot
	if (cost.Time == 0 && cost.type == BA_AUTOSHOT)
	{
		cost.type = BA_SNAPSHOT;
		cost.updateTU();
	}
	// likewise, if we don't have a snap shot available, try aimed.
	if (cost.Time == 0 && cost.type == BA_SNAPSHOT)
	{
		cost.type = BA_AIMEDSHOT;
		cost.updateTU();
	}
	const int tuKneel = (_save->getKneelReserved() && !bu->isKneeled()  && bu->getArmor()->allowsKneeling(bu->getType() == "SOLDIER")) ? bu->getKneelDownCost() : 0;
	// no aimed shot available? revert to none.
	if (cost.Time == 0 && cost.type == BA_AIMEDSHOT)
	{
		if (tuKneel > 0)
		{
			cost.type = BA_KNEEL;
		}
		else
		{
			return true;
		}
	}

	cost.Time += tuKneel;

	//current TU is less that required for reserved shoot, we can't reserved anything.
	if (!cost.haveTU() && !justChecking)
	{
		return true;
	}

	cost.Time += tu;
	cost.Energy += energy;

	if ((cost.type != BA_NONE || _save->getKneelReserved()) && !cost.haveTU())
	{
		if (!justChecking)
		{
			if (tuKneel)
			{
				switch (cost.type)
				{
				case BA_KNEEL: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_KNEELING"); break;
				default: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_KNEELING_AND_FIRING");
				}
			}
			else
			{
				switch (_save->getTUReserved())
				{
				case BA_SNAPSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_SNAP_SHOT"); break;
				case BA_AUTOSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_AUTO_SHOT"); break;
				case BA_AIMEDSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_AIMED_SHOT"); break;
				default: ;
				}
			}
		}
		return false;
	}

	return true;
}

/**
 * Checks against reserved time units and energy units.
 * @param bu Pointer to the unit.
 * @param tu Number of time units to check.
 * @param energy Number of energy units to check.
 * @param justChecking True to suppress error messages, false otherwise.
 * @return bool Whether or not we got enough time units.
 */
bool BattlescapeGame::checkReservedTU_r2(BattleUnit *bu, int tu, int energy, bool justChecking)
{
	BattleActionCost cost;
	cost.actor = bu;
	cost.type = _save->getTUReserved(); // avoid changing _tuReserved in this method
	cost.weapon = bu->getMainHandWeapon(false); // check TUs against slowest weapon if we have two weapons

	if (_save->getSide() != bu->getFaction() || _save->getSide() == FACTION_NEUTRAL)
	{
		return tu <= bu->getTimeUnits();
	}

	if (_save->getSide() == FACTION_HOSTILE && !_debugPlay) // aliens reserve TUs as a percentage rather than just enough for a single action.
	{
		AIModule *ai = bu->getAIModule();
		if (ai)
		{
			cost.type = ai->getReserveMode();
		}
		if (cost.type != BA_NONE) // step 2 B6-a (L2S2): asked for R2 always
		{
			cost.type = reserveAffordable(bu, cost.type, cost.weapon, tu, energy, justChecking, true);
		}
		cost.updateTU();
		cost.Energy += energy;
		cost.Time = tu; //override original
		int share = 0;
		switch (cost.type)
		{
		case BA_SNAPSHOT: share = (bu->getBaseStats()->tu / 3); break; // 33%
		case BA_AUTOSHOT: share = ((bu->getBaseStats()->tu / 5)*2); break; // 40%
		case BA_AIMEDSHOT: share = (bu->getBaseStats()->tu / 2); break; // 50%
		default: break;
		}
		// step 2 B6-b (L2S2): the share kept is never below the snapshot it is kept for (the reaction is a snapshot of the weapon
		// TileEngine picks; reserveAffordable above left a reserve only if that snapshot can be paid now)
		int snapT = 0;
		if (share > 0)
		{
			snapT = BattleActionCost(BA_SNAPSHOT, bu, bu->getMainHandWeapon(true, true)).Time;
			share = std::max(share, snapT);
		}
		cost.Time += share;
		const bool reserveOk = cost.Time <= 0 || cost.haveTU();
		return reserveOk;
	}

	cost.updateTU();
	// if the weapon has no autoshot, reserve TUs for snapshot
	if (cost.Time == 0 && cost.type == BA_AUTOSHOT)
	{
		cost.type = BA_SNAPSHOT;
		cost.updateTU();
	}
	// likewise, if we don't have a snap shot available, try aimed.
	if (cost.Time == 0 && cost.type == BA_SNAPSHOT)
	{
		cost.type = BA_AIMEDSHOT;
		cost.updateTU();
	}
	const int tuKneel = (_save->getKneelReserved() && !bu->isKneeled()  && bu->getArmor()->allowsKneeling(bu->getType() == "SOLDIER")) ? bu->getKneelDownCost() : 0;
	// no aimed shot available? revert to none.
	if (cost.Time == 0 && cost.type == BA_AIMEDSHOT)
	{
		if (tuKneel > 0)
		{
			cost.type = BA_KNEEL;
		}
		else
		{
			return true;
		}
	}

	cost.Time += tuKneel;

	//current TU is less that required for reserved shoot, we can't reserved anything.
	if (!cost.haveTU() && !justChecking)
	{
		return true;
	}

	cost.Time += tu;
	cost.Energy += energy;

	if ((cost.type != BA_NONE || _save->getKneelReserved()) && !cost.haveTU())
	{
		if (!justChecking)
		{
			if (tuKneel)
			{
				switch (cost.type)
				{
				case BA_KNEEL: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_KNEELING"); break;
				default: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_KNEELING_AND_FIRING");
				}
			}
			else
			{
				switch (_save->getTUReserved())
				{
				case BA_SNAPSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_SNAP_SHOT"); break;
				case BA_AUTOSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_AUTO_SHOT"); break;
				case BA_AIMEDSHOT: _parentState->warning("STR_TIME_UNITS_RESERVED_FOR_AIMED_SHOT"); break;
				default: ;
				}
			}
		}
		return false;
	}

	return true;
}

/**
 * AI2-D RESERVE_AFFORDABLE: the bench flag OXCE_AI_RESERVE_AFFORDABLE, read once (0 in a release build).
 * 0 off (AI2_BASELINE_A2H), 1 shadow (the verdict logged, play unchanged), 2 applied.
 */
int BattlescapeGame::reserveAffordableMode()
{
	static const int mode = (int)AiProbe::param("OXCE_AI_RESERVE_AFFORDABLE", 0);
	return mode;
}

/**
 * AI2-D RESERVE_AFFORDABLE: the hostile reserve (a share of base TU by aggression) exists to keep a reaction shot, and a hostile
 * unit reacts at range only with a snapshot of the weapon TileEngine picks for it (getMainHandWeapon(true, true)), only when
 * canUseWeapon, the weapon is a firearm with ammo for the snapshot and BattleActionCost(BA_SNAPSHOT).haveTU() - the same calls,
 * nothing recomputed here. If that snapshot cannot be paid with the TU the unit has now, it cannot be paid after the step either,
 * so the reserve buys nothing: like the player's rule ("current TU is less than the reserved shot, we can't reserve anything"),
 * mode 2 goes on with BA_NONE - the step then needs only its own TU and energy. An affordable snapshot keeps the old reserve.
 * Target-dependent parts of the reaction (range, line of fire) are not known here and are not judged. No RNG, no state.
 * The [AITRACE] ai2d line is written (mode 1 and up) when the old reserve blocks a real move (not justChecking).
 */
BattleActionType BattlescapeGame::reserveAffordable(BattleUnit *bu, BattleActionType reserve, BattleItem *reserveWeapon, int tu, int energy, bool justChecking, bool r2)
{
	BattleItem *w = bu->getMainHandWeapon(true, true); // the weapon TileEngine reacts with (AI: quickest)
	BattleActionCost snap(BA_SNAPSHOT, bu, w);
	const char *why = "ok";
	if (!w)
		why = "no_weapon";
	else if (!_save->canUseWeapon(w, bu, false, BA_SNAPSHOT))
		why = "cannot_use";
	else if (w->getRules()->getBattleType() != BT_FIREARM)
		why = "not_firearm";
	else if (!w->getAmmoForAction(BA_SNAPSHOT))
		why = "no_ammo";
	else if (snap.Time <= 0)
		why = "no_snap";
	else if (!snap.haveTU())
		why = bu->getTimeUnits() < snap.Time ? "tu" : "energy";
	const bool affordable = (why[0] == 'o' && why[1] == 'k');
	// step 2 B6-a (L2S2), R2: applied (2) for the hostile side's branch of checkReservedTU_r2
	const int mode = r2 ? std::max(2, reserveAffordableMode()) : reserveAffordableMode();
	if (!justChecking)
	{
		// the old reserve, as checkReservedTU computes it
		BattleActionCost old;
		old.actor = bu;
		old.type = reserve;
		old.weapon = reserveWeapon;
		old.updateTU();
		old.Energy += energy;
		old.Time = tu;
		int share = 0;
		switch (reserve)
		{
		case BA_SNAPSHOT: share = (bu->getBaseStats()->tu / 3); break;
		case BA_AUTOSHOT: share = ((bu->getBaseStats()->tu / 5)*2); break;
		case BA_AIMEDSHOT: share = (bu->getBaseStats()->tu / 2); break;
		default: break;
		}
		old.Time += share;
		const bool oldOk = old.Time <= 0 || old.haveTU();
		if (!oldOk && AiProbe::active()) // the bench's line; the player's AI3 (BetterAI) does not write it
		{
			Log(LOG_INFO) << "[AITRACE] {\"ai2d\":\"reserve\",\"rec\":" << AiProbe::nextRec() << ",\"turn\":" << _save->getTurn()
				<< ",\"unit\":" << bu->getId() << ",\"rt\":" << (int)reserve << ",\"share\":" << share
				<< ",\"rw\":\"" << (reserveWeapon ? reserveWeapon->getRules()->getType() : std::string()) << "\""
				<< ",\"w\":\"" << (w ? w->getRules()->getType() : std::string()) << "\""
				<< ",\"why\":\"" << why << "\",\"snapT\":" << snap.Time << ",\"snapE\":" << snap.Energy
				<< ",\"tu\":" << bu->getTimeUnits() << ",\"en\":" << bu->getEnergy() << ",\"stepT\":" << tu << ",\"stepE\":" << energy
				<< ",\"stepOk\":" << ((tu <= bu->getTimeUnits() && energy <= bu->getEnergy()) ? 1 : 0)
				<< ",\"afford\":" << (affordable ? 1 : 0) << ",\"applied\":" << ((mode >= 2 && !affordable) ? 1 : 0) << "}";
		}
	}
	if (mode >= 2 && !affordable)
	{
		return BA_NONE;
	}
	return reserve;
}



/**
 * Picks the first soldier that is panicking.
 * @return True when all panicking is over.
 */
bool BattlescapeGame::handlePanickingPlayer()
{
	for (auto* bu : *_save->getUnits())
	{
		if (bu->getFaction() == FACTION_PLAYER &&
			bu->getOriginalFaction() == FACTION_PLAYER &&
			handlePanickingUnit(bu))
		{
			return false;
		}
	}
	return true;
}

/**
 * Common function for handling panicking units.
 * @return False when unit not in panicking mode.
 */
bool BattlescapeGame::handlePanickingUnit(BattleUnit *unit)
{
	UnitStatus status = unit->getStatus();
	if (status != STATUS_PANICKING && status != STATUS_BERSERK) return false;
	_save->setSelectedUnit(unit);
	_parentState->getMap()->setCursorType(CT_NONE);

	// play panic/berserk sounds first
	bool soundPlayed = false;
	{
		std::vector<int> sounds;
		if (unit->getUnitRules())
		{
			// aliens, civilians, xcom HWPs
			if (status == STATUS_PANICKING)
				sounds = unit->getUnitRules()->getPanicSounds();
			else
				sounds = unit->getUnitRules()->getBerserkSounds();
		}
		else if (unit->getGeoscapeSoldier())
		{
			// xcom soldiers (male/female)
			if (unit->getGeoscapeSoldier()->getGender() == GENDER_MALE)
			{
				if (status == STATUS_PANICKING)
					sounds = unit->getGeoscapeSoldier()->getRules()->getMalePanicSounds();
				else
					sounds = unit->getGeoscapeSoldier()->getRules()->getMaleBerserkSounds();
			}
			else
			{
				if (status == STATUS_PANICKING)
					sounds = unit->getGeoscapeSoldier()->getRules()->getFemalePanicSounds();
				else
					sounds = unit->getGeoscapeSoldier()->getRules()->getFemaleBerserkSounds();
			}
		}
		if (!sounds.empty())
		{
			soundPlayed = true;
			if (sounds.size() > 1)
				playSound(sounds[RNG::generate(0, sounds.size() - 1)]);
			else
				playSound(sounds.front());
		}
	}

	// show a little infobox with the name of the unit and "... is panicking"
	Game *game = _parentState->getGame();
	if (unit->getVisible() || !Options::noAlienPanicMessages)
	{
		getMap()->getCamera()->centerOnPosition(unit->getPosition());
		if (status == STATUS_PANICKING)
		{
			game->pushState(new InfoboxState(game->getLanguage()->getString("STR_HAS_PANICKED", unit->getGender()).arg(unit->getName(game->getLanguage()))));
		}
		else
		{
			game->pushState(new InfoboxState(game->getLanguage()->getString("STR_HAS_GONE_BERSERK", unit->getGender()).arg(unit->getName(game->getLanguage()))));
		}
	}
	else if (soundPlayed)
	{
		// simulate a small pause by using an invisible infobox
		game->pushState(new InfoboxState(""));
	}


	bool flee = RNG::percent(50);
	BattleAction ba;
	ba.actor = unit;
	if (status == STATUS_PANICKING && flee) // 1/2 chance to freeze and 1/2 chance try to flee, STATUS_BERSERK is handled in the panic state.
	{
		BattleItem *item = unit->getRightHandWeapon();
		if (item)
		{
			dropItem(unit->getPosition(), item, true);
		}
		item = unit->getLeftHandWeapon();
		if (item)
		{
			dropItem(unit->getPosition(), item, true);
		}
		// let's try a few times to get a tile to run to.
		for (int i= 0; i < 20; i++)
		{
			ba.target = Position(unit->getPosition().x + RNG::generate(-5,5), unit->getPosition().y + RNG::generate(-5,5), unit->getPosition().z);

			if (i >= 10 && ba.target.z > 0) // if we've had more than our fair share of failures, try going down.
			{
				ba.target.z--;
				if (i >= 15 && ba.target.z > 0) // still failing? try further down.
				{
					ba.target.z--;
				}
			}
			if (_save->getTile(ba.target)) // sanity check the tile.
			{
				_save->getPathfinding()->calculate(ba.actor, ba.target, ba.getMoveType());
				if (_save->getPathfinding()->getStartDirection() != -1) // sanity check the path.
				{
					statePushBack(new UnitWalkBState(this, ba));
					break;
				}
			}
		}
	}
	// Time units can only be reset after everything else occurs
	statePushBack(new UnitPanicBState(this, ba.actor));

	return true;
}

/**
  * Cancels the current action the user had selected (firing, throwing,..)
  * @param bForce Force the action to be cancelled.
  * @return Whether an action was cancelled or not.
  */
bool BattlescapeGame::cancelCurrentAction(bool bForce)
{
	bool bPreviewed = Options::battleNewPreviewPath != PATH_NONE;

	if (_save->getPathfinding()->removePreview() && bPreviewed) return true;

	if (_states.empty() || bForce)
	{
		if (_currentAction.targeting)
		{
			if (_currentAction.type == BA_LAUNCH && !_currentAction.waypoints.empty())
			{
				_currentAction.waypoints.pop_back();
				if (!getMap()->getWaypoints()->empty())
				{
					getMap()->getWaypoints()->pop_back();
				}
				if (_currentAction.waypoints.empty())
				{
					_parentState->showLaunchButton(false);
				}
				return true;
			}
			else if (_currentAction.type == BA_AUTOSHOT && _currentAction.sprayTargeting && !_currentAction.waypoints.empty())
			{
				_currentAction.waypoints.pop_back();
				if (!getMap()->getWaypoints()->empty())
				{
					getMap()->getWaypoints()->pop_back();
				}

				if (_currentAction.waypoints.empty())
				{
					_currentAction.sprayTargeting = false;
					getMap()->getWaypoints()->clear();
				}
				return true;
			}
			else
			{
				if (Options::battleConfirmFireMode && !_currentAction.waypoints.empty())
				{
					_currentAction.waypoints.pop_back();
					getMap()->getWaypoints()->pop_back();
					return true;
				}
				_currentAction.targeting = false;
				_currentAction.type = BA_NONE;
				_currentAction.skillRules = nullptr;
				_currentAction.result = ""; // TODO
				setupCursor();
				_parentState->getGame()->getCursor()->setVisible(true);
				return true;
			}
		}
	}
	else if (!_states.empty() && _states.front() != 0)
	{
		_states.front()->cancel();
		return true;
	}

	return false;
}

/**
  * Cancels all selected user actions.
  */
void BattlescapeGame::cancelAllActions()
{
	_save->getPathfinding()->removePreview();

	_currentAction.waypoints.clear();
	getMap()->getWaypoints()->clear();
	_parentState->showLaunchButton(false);

	_currentAction.targeting = false;
	_currentAction.type = BA_NONE;
	_currentAction.skillRules = nullptr;
	_currentAction.result = ""; // TODO
	setupCursor();
	_parentState->getGame()->getCursor()->setVisible(true);
}

/**
 * Gets a pointer to access action members directly.
 * @return Pointer to action.
 */
BattleAction *BattlescapeGame::getCurrentAction()
{
	return &_currentAction;
}

/**
 * Determines whether an action is currently going on?
 * @return true or false.
 */
bool BattlescapeGame::isBusy() const
{
	return !_states.empty();
}

/**
 * Activates primary action (left click).
 * @param pos Position on the map.
 */
void BattlescapeGame::primaryAction(Position pos)
{
	bool bPreviewed = Options::battleNewPreviewPath != PATH_NONE;

	getMap()->resetObstacles();

	if (_currentAction.targeting && _save->getSelectedUnit())
	{
		if (_currentAction.type != BA_THROW && _currentAction.weapon && _currentAction.weapon->getRules()->isOutOfRange(_currentAction.actor->distance3dToPositionSq(pos)))
		{
			_parentState->warning("STR_OUT_OF_RANGE");
			return;
		}
		if (_currentAction.type == BA_LAUNCH)
		{
			int maxWaypoints = _currentAction.weapon->getCurrentWaypoints();
			if ((int)_currentAction.waypoints.size() < maxWaypoints || maxWaypoints == -1)
			{
				_parentState->showLaunchButton(true);
				_currentAction.waypoints.push_back(pos);
				getMap()->getWaypoints()->push_back(pos);
			}
		}
		else if (_currentAction.sprayTargeting) // Special "spray" autoshot that allows placing shots between waypoints
		{
			int maxWaypoints = _currentAction.weapon->getRules()->getSprayWaypoints();
			if ((int)_currentAction.waypoints.size() >= maxWaypoints ||
				(_save->isCtrlPressed(true) && _save->isShiftPressed(true)) ||
				(!Options::battleConfirmFireMode && (int)_currentAction.waypoints.size() == maxWaypoints - 1))
			{
				// If we're firing early, pick one last waypoint.
				if ((int)_currentAction.waypoints.size() < maxWaypoints)
				{
					_currentAction.waypoints.push_back(pos);
					getMap()->getWaypoints()->push_back(pos);
				}

				getMap()->setCursorType(CT_NONE);

				// Populate the action's waypoints with the positions we want to fire at
				// Start from the last shot and move to the first, since we'll be using the last element first and then pop_back()
				int numberOfShots = _currentAction.weapon->getRules()->getConfigAuto()->shots;
				int numberOfWaypoints = _currentAction.waypoints.size();
				_currentAction.waypoints.clear();
				for (int i = numberOfShots - 1; i > 0; --i)
				{
					// Evenly space shots along the waypoints according to number of waypoints and the number of shots
					// Use voxel positions to get more uniform spacing
					// We add Position(8, 8, 12) to target middle of tile
					int waypointIndex = std::max(0, std::min(numberOfWaypoints - 1, i * (numberOfWaypoints - 1) / (numberOfShots - 1)));
					Position previousWaypoint = getMap()->getWaypoints()->at(waypointIndex).toVoxel() + TileEngine::voxelTileCenter;
					Position nextWaypoint = getMap()->getWaypoints()->at(std::min((int)getMap()->getWaypoints()->size() - 1, waypointIndex + 1)).toVoxel() + TileEngine::voxelTileCenter;
					Position targetPos;
					targetPos.x = previousWaypoint.x + (nextWaypoint.x - previousWaypoint.x) * (i * (numberOfWaypoints - 1) % (numberOfShots - 1)) / (numberOfShots - 1);
					targetPos.y = previousWaypoint.y + (nextWaypoint.y - previousWaypoint.y) * (i * (numberOfWaypoints - 1) % (numberOfShots - 1)) / (numberOfShots - 1);
					targetPos.z = previousWaypoint.z + (nextWaypoint.z - previousWaypoint.z) * (i * (numberOfWaypoints - 1) % (numberOfShots - 1)) / (numberOfShots - 1);

					_currentAction.waypoints.push_back(targetPos);
				}
				_currentAction.waypoints.push_back(getMap()->getWaypoints()->front().toVoxel() + TileEngine::voxelTileCenter);
				_currentAction.target = _currentAction.waypoints.back().toTile();

				getMap()->getWaypoints()->clear();
				_parentState->getGame()->getCursor()->setVisible(false);
				_currentAction.cameraPosition = getMap()->getCamera()->getMapOffset();
				_states.push_back(new ProjectileFlyBState(this, _currentAction));
				statePushFront(new UnitTurnBState(this, _currentAction));
				_currentAction.sprayTargeting = false;
				_currentAction.waypoints.clear();
			}
			else if ((int)_currentAction.waypoints.size() < maxWaypoints)
			{
				_currentAction.waypoints.push_back(pos);
				getMap()->getWaypoints()->push_back(pos);
			}
		}
		else if (_currentAction.type == BA_AUTOSHOT &&
			_currentAction.weapon->getRules()->getSprayWaypoints() > 0 &&
			_save->isCtrlPressed(true) &&
			_save->isShiftPressed(true) &&
			_currentAction.waypoints.empty()) // Starts the spray autoshot targeting
		{
			_currentAction.sprayTargeting = true;
			_currentAction.waypoints.push_back(pos);
			getMap()->getWaypoints()->push_back(pos);
		}
		else if (_currentAction.type == BA_USE && _currentAction.weapon->getRules()->getBattleType() == BT_MINDPROBE)
		{
			auto* targetUnit = _save->selectUnit(pos);
			if (targetUnit && targetUnit->getFaction() != _save->getSelectedUnit()->getFaction() && targetUnit->getVisible())
			{
				if (!_currentAction.weapon->getRules()->isLOSRequired() ||
					(_currentAction.actor->getFaction() == FACTION_PLAYER && targetUnit->getFaction() != FACTION_HOSTILE) ||
					_currentAction.actor->hasVisibleUnit(targetUnit))
				{
					std::string error;
					if (_currentAction.spendTU(&error))
					{
						_parentState->getGame()->getMod()->getSoundByDepth(_save->getDepth(), _currentAction.weapon->getRules()->getHitSound())->play(-1, getMap()->getSoundAngle(pos));
						_parentState->getGame()->pushState (new UnitInfoState(targetUnit, _parentState, false, true));
						cancelCurrentAction();
					}
					else
					{
						_parentState->warning(error);
					}
				}
				else
				{
					_parentState->warning("STR_LINE_OF_SIGHT_REQUIRED");
				}
			}
		}
		else if ((_currentAction.type == BA_PANIC || _currentAction.type == BA_MINDCONTROL || _currentAction.type == BA_USE) && _currentAction.weapon->getRules()->getBattleType() == BT_PSIAMP)
		{
			auto* targetUnit = _save->selectUnit(pos);
			if (targetUnit)
			{
				const UnitFaction targetFaction = targetUnit->getFaction();
				const UnitFaction attackerFaction = _currentAction.actor->getFaction();

				bool knowTarget = true;
				if (attackerFaction == FACTION_PLAYER || attackerFaction == FACTION_NEUTRAL)
				{
					knowTarget = targetUnit->getVisible();
				}
				else if (attackerFaction == FACTION_HOSTILE) // for debugging
				{
					if (targetFaction != FACTION_HOSTILE)
					{
						knowTarget = _currentAction.actor->getAIModule()
							? _currentAction.actor->getAIModule()->validTarget(targetUnit, false, true) // different flags than AI used because AI consider strategy
							: false;
					}
					else
					{
						knowTarget = true;
					}
				}

				bool psiTargetAllowed = knowTarget && _currentAction.weapon->getRules()->isTargetAllowed(targetFaction, attackerFaction);
				if (_currentAction.type == BA_MINDCONTROL && attackerFaction == targetFaction)
				{
					// no mind controlling allies, unwanted side effects
					psiTargetAllowed = false;
				}
				else if (_currentAction.type == BA_PANIC && targetUnit->getUnitRules() && !targetUnit->getUnitRules()->canPanic())
				{
					psiTargetAllowed = false;
				}
				else if (_currentAction.type == BA_MINDCONTROL && targetUnit->getUnitRules() && !targetUnit->getUnitRules()->canBeMindControlled())
				{
					psiTargetAllowed = false;
				}

				if (psiTargetAllowed)
				{
					_currentAction.updateTU();
					_currentAction.target = pos;
					if (!_currentAction.weapon->getRules()->isLOSRequired() ||
						(attackerFaction == FACTION_PLAYER && targetFaction != FACTION_HOSTILE) ||
						_currentAction.actor->hasVisibleUnit(targetUnit))
					{
						// get the sound/animation started
						getMap()->setCursorType(CT_NONE);
						_parentState->getGame()->getCursor()->setVisible(false);
						_currentAction.cameraPosition = getMap()->getCamera()->getMapOffset();
						statePushBack(new PsiAttackBState(this, _currentAction));
					}
					else
					{
						_parentState->warning("STR_LINE_OF_SIGHT_REQUIRED");
					}
				}
				else if (knowTarget)
				{
					//TODO: add `warning` that we can't target given unit
				}
			}
		}
		else if (Options::battleConfirmFireMode && (_currentAction.waypoints.empty() || pos != _currentAction.waypoints.front()))
		{
			_currentAction.waypoints.clear();
			_currentAction.waypoints.push_back(pos);
			getMap()->getWaypoints()->clear();
			getMap()->getWaypoints()->push_back(pos);
		}
		else
		{
			_currentAction.target = pos;
			getMap()->setCursorType(CT_NONE);

			if (Options::battleConfirmFireMode)
			{
				_currentAction.waypoints.clear();
				getMap()->getWaypoints()->clear();
			}

			_parentState->getGame()->getCursor()->setVisible(false);
			_currentAction.cameraPosition = getMap()->getCamera()->getMapOffset();
			_states.push_back(new ProjectileFlyBState(this, _currentAction));
			statePushFront(new UnitTurnBState(this, _currentAction)); // first of all turn towards the target
		}
	}
	else
	{
		_currentAction.actor = _save->getSelectedUnit();
		BattleUnit *unit = _save->selectUnit(pos);
		if (unit && unit == _save->getSelectedUnit() && (unit->getVisible() || _debugPlay))
		{
			playUnitResponseSound(unit, 3); // "annoyed" sound
		}
		if (unit && unit != _save->getSelectedUnit() && (unit->getVisible() || _debugPlay))
		{
		//  -= select unit =-
			if (unit->getFaction() == _save->getSide())
			{
				_save->setSelectedUnit(unit);
				_parentState->updateSoldierInfo();
				cancelCurrentAction();
				setupCursor();
				_currentAction.actor = unit;
				playUnitResponseSound(unit, 0); // "select unit" sound
			}
		}
		else if (playableUnitSelected())
		{
			bool isCtrlPressed = Options::strafe && _save->isCtrlPressed(true);
			bool isAltPressed = Options::strafe && _save->isAltPressed(true);
			bool isShiftPressed = _save->isShiftPressed(true);
			if (bPreviewed && (
				_currentAction.target != pos ||
				_save->getPathfinding()->isModifierCtrlUsed() != isCtrlPressed ||
				_save->getPathfinding()->isModifierAltUsed() != isAltPressed))
			{
				_save->getPathfinding()->removePreview();
			}
			_currentAction.target = pos;

			if (!_save->isPreview())
			{
				_save->getPathfinding()->calculate(_currentAction.actor, _currentAction.target, BAM_NORMAL); // precalculate move

				_currentAction.strafe = false;
				_currentAction.run = false;
				_currentAction.sneak = false;

			if (isCtrlPressed)
			{
				if (_save->getPathfinding()->getPath().size() > 1 || isAltPressed)
				{
					_currentAction.run = _save->getSelectedUnit()->getArmor()->allowsRunning(_save->getSelectedUnit()->isSmallUnit());
				}
				else
				{
					_currentAction.strafe = _save->getSelectedUnit()->getArmor()->allowsStrafing(_save->getSelectedUnit()->isSmallUnit());
				}
			}
			else if (isAltPressed)
			{
				_currentAction.sneak = _save->getSelectedUnit()->getArmor()->allowsSneaking(_save->getSelectedUnit()->isSmallUnit());
			}

				// recalculate path after setting new move types
				if (BAM_NORMAL != _currentAction.getMoveType())
				{
					_save->getPathfinding()->calculate(_currentAction.actor, _currentAction.target, _currentAction.getMoveType());
				}

				// if running or shifting, ignore spotted enemies (i.e. don't stop)
				_currentAction.ignoreSpottedEnemies = (_currentAction.run && Mod::EXTENDED_RUNNING_COST) || isShiftPressed;

				if (bPreviewed && !_save->getPathfinding()->previewPath() && _save->getPathfinding()->getStartDirection() != -1)
				{
					_save->getPathfinding()->removePreview();
					bPreviewed = false;
				}
			}
			else
			{
				_save->getPathfinding()->calculateTeleportDestination(_currentAction.actor, _currentAction.target, BAM_NORMAL);
				if (bPreviewed && !_save->getPathfinding()->previewPath())
				{
					_save->getPathfinding()->removePreview();
					bPreviewed = false;
				}
			}
				
			if (!bPreviewed )
			{
				if (_save->getPathfinding()->getStartDirection() != -1)
				{
					//  -= start walking =-
					getMap()->setCursorType(CT_NONE);
					_parentState->getGame()->getCursor()->setVisible(false);
					statePushBack(new UnitWalkBState(this, _currentAction));
					playUnitResponseSound(_currentAction.actor, 1); // "start moving" sound
				}
				else if (auto tpPos = _save->getPathfinding()->getTeleportDestination(); _save->isPreview() && tpPos)
				{
					_currentAction.target = *tpPos;
					statePushBack(new UnitTeleportingState(this, _currentAction));
				}
			}
		}
	}
}

/**
 * Activates secondary action (right click).
 * @param pos Position on the map.
 */
void BattlescapeGame::secondaryAction(Position pos)
{
	//  -= turn to or open door =-
	_currentAction.target = pos;
	_currentAction.actor = _save->getSelectedUnit();
	_currentAction.strafe = Options::strafe && _save->isCtrlPressed(true) && _save->getSelectedUnit()->getTurretType() > -1;
	statePushBack(new UnitTurnBState(this, _currentAction));
}

/**
 * Handler for the blaster launcher button.
 */
void BattlescapeGame::launchAction()
{
	_parentState->showLaunchButton(false);
	getMap()->getWaypoints()->clear();
	_currentAction.target = _currentAction.waypoints.front();
	getMap()->setCursorType(CT_NONE);
	_parentState->getGame()->getCursor()->setVisible(false);
	_currentAction.cameraPosition = getMap()->getCamera()->getMapOffset();
	_states.push_back(new ProjectileFlyBState(this, _currentAction));
	statePushFront(new UnitTurnBState(this, _currentAction)); // first of all turn towards the target
}

/**
 * Handler for the psi button.
 */
void BattlescapeGame::psiButtonAction()
{
	if (!_currentAction.waypoints.empty()) // in case waypoints were set with a blaster launcher, avoid accidental misclick
		return;
	BattleItem *item = _save->getSelectedUnit()->getSpecialWeapon(BT_PSIAMP);
	_currentAction.type = BA_NONE;
	if (item->getRules()->getCostPanic().Time > 0)
	{
		_currentAction.type = BA_PANIC;
	}
	else if (item->getRules()->getCostUse().Time > 0)
	{
		_currentAction.type = BA_USE;
	}
	if (_currentAction.type != BA_NONE)
	{
		_currentAction.targeting = true;
		_currentAction.weapon = item;
		_currentAction.updateTU();
		setupCursor();
	}
}

/**
 * Handler for the psi attack result message.
 */
void BattlescapeGame::psiAttackMessage(BattleActionAttack attack, BattleUnit *victim)
{
	if (victim)
	{
		Game *game = getSave()->getBattleState()->getGame();
		if (attack.attacker->getFaction() == FACTION_HOSTILE)
		{
			// show a little infobox with the name of the unit and "... is under alien control"
			if (attack.type == BA_MINDCONTROL)
				game->pushState(new InfoboxState(game->getLanguage()->getString("STR_IS_UNDER_ALIEN_CONTROL", victim->getGender()).arg(victim->getName(game->getLanguage()))));
		}
		else
		{
			// show a little infobox if it's successful
			if (attack.type == BA_PANIC)
				game->pushState(new InfoboxState(game->getLanguage()->getString("STR_MORALE_ATTACK_SUCCESSFUL")));
			else if (attack.type == BA_MINDCONTROL)
			{
				if (attack.weapon_item->getRules()->convertToCivilian() && victim->getOriginalFaction() == FACTION_HOSTILE)
					game->pushState(new InfoboxState(game->getLanguage()->getString("STR_MIND_CONTROL_SUCCESSFUL_ALT")));
				else
					game->pushState(new InfoboxState(game->getLanguage()->getString("STR_MIND_CONTROL_SUCCESSFUL")));
			}
			getSave()->getBattleState()->updateSoldierInfo();
		}
	}
}


/**
 * Moves a unit up or down.
 * @param unit The unit.
 * @param dir Direction DIR_UP or DIR_DOWN.
 */
void BattlescapeGame::moveUpDown(BattleUnit *unit, int dir)
{
	_currentAction.target = unit->getPosition();
	if (dir == Pathfinding::DIR_UP)
	{
		_currentAction.target.z++;
	}
	else
	{
		_currentAction.target.z--;
	}
	getMap()->setCursorType(CT_NONE);
	_parentState->getGame()->getCursor()->setVisible(false);
	if (_save->getSelectedUnit()->isKneeled())
	{
		kneel(_save->getSelectedUnit());
	}
	_save->getPathfinding()->calculate(_currentAction.actor, _currentAction.target, _currentAction.getMoveType());
	statePushBack(new UnitWalkBState(this, _currentAction));
}

/**
 * Requests the end of the turn (waits for explosions etc to really end the turn).
 */
void BattlescapeGame::requestEndTurn(bool askForConfirmation)
{
	cancelCurrentAction();

	if (askForConfirmation)
	{
		if (_endConfirmationHandled)
			return;

		// check for fatal wounds
		int soldiersWithFatalWounds = 0;
		for (const auto* bu : *_save->getUnits())
		{
			if (bu->getOriginalFaction() == FACTION_PLAYER && bu->getStatus() != STATUS_DEAD && bu->getFatalWounds() > 0)
				soldiersWithFatalWounds++;
		}

		if (soldiersWithFatalWounds > 0)
		{
			// confirm end of turn/mission
			_parentState->getGame()->pushState(new ConfirmEndMissionState(_save, soldiersWithFatalWounds, this));
			_endConfirmationHandled = true;
		}
		else
		{
			if (!_endTurnRequested)
			{
				_endTurnRequested = true;
				statePushBack(0);
			}
		}
	}
	else
	{
		if (!_endTurnRequested)
		{
			_endTurnRequested = true;
			statePushBack(0);
		}
	}
}

/**
 * Sets the TU reserved type.
 * @param tur A BattleActionType.
 * @param player is this requested by the player?
 */
void BattlescapeGame::setTUReserved(BattleActionType tur)
{
	_save->setTUReserved(tur);
}

/**
 * Drops an item to the floor and affects it with gravity.
 * @param position Position to spawn the item.
 * @param item Pointer to the item.
 * @param newItem Bool whether this is a new item.
 * @param removeItem Bool whether to remove the item from the owner.
 */
void BattlescapeGame::dropItem(Position position, BattleItem *item, bool removeItem, bool updateLight)
{
	_save->getTileEngine()->itemDrop(_save->getTile(position), item, updateLight);
}

/**
 * XP-000208: an item thrown by a soldier has landed (dropItem) on the tile of another soldier of the player's side;
 * that one takes it into a hand, the right first and then the left, as if he picked it up from the ground in the
 * inventory: the same hand test as Inventory::useHand and the same price, BattleItem::getMoveToCost(hand) from the
 * ground. A primed item, no free hand or not enough TU - the item stays on the ground as it fell. Only in the
 * player's turn, only for the player's own soldiers (not mind-controlled ones), never the thrower himself.
 * @param thrower The unit that threw the item.
 * @param item The item, already on the ground.
 * @return Whether the item went into a hand.
 */
bool BattlescapeGame::catchThrownItem(const BattleUnit *thrower, BattleItem *item)
{
	if (!Options::oxceCatchThrown || !thrower || !item || _save->getSide() != FACTION_PLAYER)
	{
		return false;
	}
	if (thrower->getFaction() != FACTION_PLAYER || thrower->getOriginalFaction() != FACTION_PLAYER)
	{
		return false;
	}
	Tile *tile = item->getTile();
	if (!tile || item->getSlot() != getMod()->getInventoryGround() || item->getFuseTimer() > -1 || item->getRules()->isFixed())
	{
		return false;
	}
	BattleUnit *catcher = tile->getUnit();
	if (!catcher || catcher == thrower || catcher->getTile() != tile || catcher->getStatus() != STATUS_STANDING || catcher->isOut() ||
		catcher->getFaction() != FACTION_PLAYER || catcher->getOriginalFaction() != FACTION_PLAYER)
	{
		return false;
	}
	const RuleInventory *hands[] = { getMod()->getInventoryRightHand(), getMod()->getInventoryLeftHand() };
	BattleItem *inHand[] = { catcher->getRightHandWeapon(), catcher->getLeftHandWeapon() };
	for (int i = 0; i < 2; ++i)
	{
		const RuleInventory *hand = hands[i];
		if (hand && !inHand[i] && item->getRules()->canBePlacedIntoInventorySection(hand) && hand->fitItemInSlot(item->getRules(), 0, 0))
		{
			if (!catcher->spendTimeUnits(item->getMoveToCost(hand)))
			{
				return false;
			}
			_save->getTileEngine()->itemMoveInventory(tile, catcher, item, hand, 0, 0);
			_save->getTileEngine()->calculateLighting(LL_ITEMS, tile->getPosition());
			_save->getTileEngine()->calculateFOV(tile->getPosition(), item->getVisibilityUpdateRange(), false);
			return true;
		}
	}
	return false;
}

/**
 * Converts a unit into a unit of another type.
 * @param unit The unit to convert.
 * @return Pointer to the new unit.
 */
BattleUnit *BattlescapeGame::convertUnit(BattleUnit *unit)
{
	_parentState->resetUiButton();

	return getSave()->convertUnit(unit);
}

/**
 * Spawns a new unit mid-battle
 * @param attack BattleActionAttack that calls to spawn the unit
 * @param position Tile position to try and spawn unit on
 */
void BattlescapeGame::spawnNewUnit(BattleItem *item)
{
	spawnNewUnit(BattleActionAttack{ BA_NONE, nullptr, item, item, }, item->getTile()->getPosition());
}

void BattlescapeGame::spawnNewUnit(BattleActionAttack attack, Position position)
{
	if (!attack.damage_item) // no idea how this happened, but make sure we have an item
		return;

	const RuleItem *item = attack.damage_item->getRules();
	const Unit *type = item->getSpawnUnit();

	if (!type)
		return;

	int chance = item->getSpawnUnitChance();
	if (auto* conf = attack.weapon_item ? attack.weapon_item->getActionConf(attack.type) : nullptr)
	{
		chance = useIntNullable(conf->ammoSpawnUnitChanceOverride, chance);
	}

	if (!RNG::percent(chance))
	{
		return;
	}


	BattleUnit* owner = attack.attacker;
	if (owner == nullptr)
	{
		owner = attack.damage_item->getOwner();
		if (owner == nullptr)
		{
			owner = attack.damage_item->getPreviousOwner();
		}
	}

	// Check which faction the new unit will be
	UnitFaction faction;
	if (item->getSpawnUnitFaction() == FACTION_NONE && owner)
	{
		faction = owner->getFaction();
	}
	else
	{
		switch (item->getSpawnUnitFaction())
		{
			case 0:
				faction = FACTION_PLAYER;
				break;
			case 1:
				faction = FACTION_HOSTILE;
				break;
			case 2:
				faction = FACTION_NEUTRAL;
				break;
			default:
				faction = FACTION_HOSTILE;
				break;
		}
	}

	if (_save->isPreview() && faction != FACTION_PLAYER)
	{
		return;
	}

	_save->placeNewUnit(type, faction, position, attack.attacker ? (attack.attacker->getDirection() + 4) % 8 : 0, attack.attacker ? attack.attacker->getDirection() : -1, owner);
}

/**
 * Spawns a new item mid-battle
 * @param attack BattleActionAttack that calls to spawn the item
 * @param position Tile position to try and spawn item on
 */
void BattlescapeGame::spawnNewItem(BattleItem *item)
{
	spawnNewItem(BattleActionAttack{ BA_NONE, nullptr, item, item, }, item->getTile()->getPosition());
}

void BattlescapeGame::spawnNewItem(BattleActionAttack attack, Position position)
{
	if (!attack.damage_item) // no idea how this happened, but make sure we have an item
		return;

	const RuleItem *item = attack.damage_item->getRules();
	const RuleItem *type = item->getSpawnItem();

	if (!type)
		return;

	int chance = item->getSpawnItemChance();
	if (auto* conf = attack.weapon_item ? attack.weapon_item->getActionConf(attack.type) : nullptr)
	{
		chance = useIntNullable(conf->ammoSpawnItemChanceOverride, chance);
	}

	if (!RNG::percent(chance))
	{
		return;
	}

	BattleUnit* owner = attack.attacker;
	if (owner == nullptr)
	{
		owner = attack.damage_item->getOwner();
		if (owner == nullptr)
		{
			owner = attack.damage_item->getPreviousOwner();
		}
	}

	// Create the item
	auto* newItem = _save->createTempItem(type);

	auto* tile  = _save->getTile(position);

	if (tile) // Place the item and initialize it in the battlescape
	{
		tile->addItem(newItem, getMod()->getInventoryGround());
		newItem->setPreviousOwner(owner);
		_save->getItems()->push_back(newItem);
		_save->initItem(newItem, owner);

		getTileEngine()->applyGravity(newItem->getTile());
		if (newItem->getGlow())
		{
			tile = newItem->getTile(); //item could drop down
			getTileEngine()->calculateLighting(LL_ITEMS, tile->getPosition());
			getTileEngine()->calculateFOV(tile->getPosition(), newItem->getVisibilityUpdateRange(), false);
		}
	}
	else
	{
		delete newItem;
	}
}

/**
 * Spawns units from items primed before battle
 */
void BattlescapeGame::spawnFromPrimedItems()
{
	std::vector<BattleItem*> itemsSpawningUnits;

	for (auto* bi : *_save->getItems())
	{
		if (bi->isOwnerIgnored() || !bi->getTile())
		{
			continue;
		}
		if ((bi->getRules()->getSpawnUnit() || bi->getRules()->getSpawnItem()) && !bi->getXCOMProperty() && !bi->isSpecialWeapon())
		{
			if (bi->getRules()->getBattleType() == BT_GRENADE && bi->getFuseTimer() == 0 && bi->isFuseEnabled())
			{
				itemsSpawningUnits.push_back(bi);
			}
		}
	}

	for (auto* item : itemsSpawningUnits)
	{
		spawnNewUnit(item);
		spawnNewItem(item);
		_save->removeItem(item);
	}
}

/**
 * Removes spawned units that belong to the player to avoid dealing with recovery
 */
void BattlescapeGame::removeSummonedPlayerUnits()
{
	std::vector<const Unit*> resummonAsCivilians;

	auto buIt = _save->getUnits()->begin();
	while (buIt != _save->getUnits()->end())
	{
		auto* bu = (*buIt);
		if (!bu->isSummonedPlayerUnit())
		{
			++buIt;
		}
		else
		{
			if (bu->getStatus() != STATUS_DEAD && bu->getUnitRules())
			{
				if (bu->getUnitRules()->isRecoverableAsCivilian())
				{
					resummonAsCivilians.push_back(bu->getUnitRules());
				}
			}

			if (bu->getStatus() == STATUS_UNCONSCIOUS || bu->getStatus() == STATUS_DEAD)
				_save->removeUnconsciousBodyItem(bu);

			//remove all items from unit
			bu->removeSpecialWeapons(_save);
			auto invCopy = *bu->getInventory();
			for (auto* bi : invCopy)
			{
				_save->removeItem(bi);
			}

			bu->setTile(nullptr, _save);
			_save->clearUnitSelection(bu);
			delete bu;
			buIt = _save->getUnits()->erase(buIt);
		}
	}

	for (auto* unitType : resummonAsCivilians)
	{
		BattleUnit *newUnit = new BattleUnit(getMod(),
			unitType,
			FACTION_NEUTRAL,
			_save->getUnits()->back()->getId() + 1,
			_save->getEnviroEffects(),
			unitType->getArmor(),
			nullptr,
			getDepth(),
			_save->getStartingCondition());

		// just bare minimum, this unit will never be used for anything except recovery (not even for scoring)
		newUnit->setTile(nullptr, _save);
		newUnit->setPosition(TileEngine::invalid);
		newUnit->markAsResummonedFakeCivilian();
		_save->getUnits()->push_back(newUnit);
	}
}

/**
 * Tally summoned player-controlled VIPs. We may still need to correct this in the Debriefing.
 */
void BattlescapeGame::tallySummonedVIPs()
{
	EscapeType escapeType = _save->getVIPEscapeType();
	for (const auto* unit : *_save->getUnits())
	{
		if (unit->isVIP() && unit->isSummonedPlayerUnit())
		{
			if (unit->getStatus() == STATUS_DEAD)
			{
				_save->addLostVIP(unit->getValueVIP());
			}
			else if (escapeType == ESCAPE_EXIT)
			{
				if (unit->isInExitArea(END_POINT))
					_save->addSavedVIP(unit->getValueVIP());
				else
					_save->addLostVIP(unit->getValueVIP());
			}
			else if (escapeType == ESCAPE_ENTRY)
			{
				if (unit->isInExitArea(START_POINT))
					_save->addSavedVIP(unit->getValueVIP());
				else
					_save->addLostVIP(unit->getValueVIP());
			}
			else if (escapeType == ESCAPE_EITHER)
			{
				if (unit->isInExitArea(START_POINT) || unit->isInExitArea(END_POINT))
					_save->addSavedVIP(unit->getValueVIP());
				else
					_save->addLostVIP(unit->getValueVIP());
			}
			else //if (escapeType == ESCAPE_NONE)
			{
				if (unit->isInExitArea(START_POINT))
					_save->addSavedVIP(unit->getValueVIP()); // waiting in craft, saved even if aborted
				else
					_save->addWaitingOutsideVIP(unit->getValueVIP()); // waiting outside, lost if aborted
			}
		}
	}
}

/**
 * Gets the map.
 * @return map.
 */
Map *BattlescapeGame::getMap()
{
	return _parentState->getMap();
}

/**
 * Gets the save.
 * @return save.
 */
SavedBattleGame *BattlescapeGame::getSave()
{
	return _save;
}

/**
 * Gets the tile engine.
 * @return tile engine.
 */
TileEngine *BattlescapeGame::getTileEngine()
{
	return _save->getTileEngine();
}

/**
 * Gets the pathfinding.
 * @return pathfinding.
 */
Pathfinding *BattlescapeGame::getPathfinding()
{
	return _save->getPathfinding();
}

/**
 * Gets the mod.
 * @return mod.
 */
Mod *BattlescapeGame::getMod()
{
	return _parentState->getGame()->getMod();
}


/**
 * Tries to find an item and pick it up if possible.
 * @return True if an item was picked up, false otherwise.
 */
bool BattlescapeGame::findItem(BattleAction *action, bool pickUpWeaponsMoreActively, bool& walkToItem)
{
	if (AiProbe::r2Foe(action->actor))
	{
		return findItem_r2(action, pickUpWeaponsMoreActively, walkToItem);
	}
	// terrorists don't have hands.
	if (action->actor->getRankString() != "STR_LIVE_TERRORIST" || pickUpWeaponsMoreActively)
	{
		// pick the best available item
		BattleItem *targetItem = surveyItems(action, pickUpWeaponsMoreActively);
		// make sure it's worth taking
		if (targetItem && worthTaking(targetItem, action, pickUpWeaponsMoreActively))
		{
			// if we're already standing on it...
			if (targetItem->getTile()->getPosition() == action->actor->getPosition())
			{
				// try to pick it up
				if (takeItemFromGround(targetItem, action) == 0)
				{
					// if it isn't loaded or it is ammo
					if (!targetItem->haveAnyAmmo())
					{
						// try to load our weapon
						action->actor->reloadAmmo();
					}
					if (targetItem->getGlow())
					{
						_save->getTileEngine()->calculateLighting(LL_ITEMS, action->actor->getPosition());
						_save->getTileEngine()->calculateFOV(action->actor->getPosition(), targetItem->getVisibilityUpdateRange(), false);
					}
					return true;
				}
			}
			else if (!targetItem->getTile()->getUnit() || targetItem->getTile()->getUnit()->isOut())
			{
				// if we're not standing on it, we should try to get to it.
				action->target = targetItem->getTile()->getPosition();
				action->type = BA_WALK;
				walkToItem = true;
				if (pickUpWeaponsMoreActively)
				{
					// don't end the turn after walking 1-2 tiles... pick up a weapon and shoot!
					action->finalAction = false;
					action->desperate = false;
					action->actor->setHiding(false);
				}
			}
		}
	}
	return false;
}

bool BattlescapeGame::findItem_r2(BattleAction *action, bool pickUpWeaponsMoreActively, bool& walkToItem)
{
	// terrorists don't have hands.
	if (action->actor->getRankString() != "STR_LIVE_TERRORIST" || pickUpWeaponsMoreActively)
	{
		// Every candidate in the order of its worth, the real inventory and the route asked before the walk
		// (was: surveyItems() and the first candidate only)
		return findItemChecked(action, pickUpWeaponsMoreActively, walkToItem);
	}
	return false;
}


/**
 * Searches through items on the map that were dropped on an alien turn, then picks the most "attractive" one.
 * @param action A pointer to the action being performed.
 * @return The item to attempt to take.
 */
BattleItem *BattlescapeGame::surveyItems(BattleAction *action, bool pickUpWeaponsMoreActively)
{
	std::vector<BattleItem*> droppedItems;

	// first fill a vector with items on the ground that were dropped on the alien turn, and have an attraction value.
	for (auto* bi : *_save->getItems())
	{
		if (bi->isOwnerIgnored())
		{
			continue;
		}

		if (bi->getRules()->getAttraction())
		{
			if (bi->getTurnFlag() || pickUpWeaponsMoreActively)
			{

				if (bi->getSlot() && bi->getSlot()->getType() == INV_GROUND && bi->getTile() && !bi->getTile()->getDangerous())
				{
					droppedItems.push_back(bi);
				}
			}
		}
	}

	BattleItem *targetItem = 0;
	int maxWorth = 0;

	// now select the most suitable candidate depending on attractiveness and distance
	// (are we still talking about items?)
	for (auto* bi : droppedItems)
	{
		if (bi->getTile()->getDangerous())
		{
			continue;
		}
		int currentWorth = bi->getRules()->getAttraction() / ((Position::distance2d(action->actor->getPosition(), bi->getTile()->getPosition()) * 2)+1);
		if (currentWorth > maxWorth)
		{
			if (bi->getTile()->getTUCost(O_OBJECT, action->actor->getMovementType()) == 255)
			{
				// Note: full pathfinding check will be done later, this is just a small optimisation
				bi->getTile()->setDangerous(true);
				continue;
			}
			maxWorth = currentWorth;
			targetItem = bi;
		}
	}

	return targetItem;
}


/**
 * Assesses whether this item is worth trying to pick up, taking into account how many units we see,
 * whether or not the Weapon has ammo, and if we have ammo FOR it,
 * or, if it's ammo, checks if we have the weapon to go with it,
 * assesses the attraction value of the item and compares it with the distance to the object,
 * then returns false anyway.
 * @param item The item to attempt to take.
 * @param action A pointer to the action being performed.
 * @return false.
 */
bool BattlescapeGame::worthTaking(BattleItem* item, BattleAction *action, bool pickUpWeaponsMoreActively)
{
	if (AiProbe::r2Foe(action->actor))
	{
		return worthTaking_r2(item, action, pickUpWeaponsMoreActively);
	}
	int worthToTake = 0;

	// don't even think about making a move for that gun if you can see a target, for some reason
	// (maybe this should check for enemies spotting the tile the item is on?)
	if (action->actor->getVisibleUnits()->empty() || pickUpWeaponsMoreActively)
	{
		// retrieve an insignificantly low value from the ruleset.
		worthToTake = item->getRules()->getAttraction();

		// it's always going to be worth while to try and take a blaster launcher, apparently
		if (item->getRules()->getBattleType() == BT_FIREARM && item->getCurrentWaypoints() == 0)
		{
			// we only want weapons that HAVE ammo, or weapons that we have ammo FOR
			bool ammoFound = true;
			if (!item->haveAnyAmmo())
			{
				ammoFound = false;
				for (const auto* bi : *action->actor->getInventory())
				{
					if (bi->getRules()->getBattleType() == BT_AMMO)
					{
						if (item->getRules()->getSlotForAmmo(bi->getRules()) != -1)
						{
							ammoFound = true;
							break;
						}
					}
				}
			}
			if (!ammoFound)
			{
				return false;
			}
		}

		if (item->getRules()->getBattleType() == BT_AMMO)
		{
			// similar to the above, but this time we're checking if the ammo is suitable for a weapon we have.
			bool weaponFound = false;
			for (const auto* bi : *action->actor->getInventory())
			{
				if (bi->getRules()->getBattleType() == BT_FIREARM)
				{
					if (bi->getRules()->getSlotForAmmo(item->getRules()) != -1)
					{
						weaponFound = true;
						break;
					}
				}
			}
			if (!weaponFound)
			{
				return false;
			}
		}
	}

	if (worthToTake)
	{
		// use bad logic to determine if we'll have room for the item
		int freeSlots = 25;
		for (const auto* bi : *action->actor->getInventory())
		{
			freeSlots -= bi->getRules()->getInventoryHeight() * bi->getRules()->getInventoryWidth();
		}
		int size = item->getRules()->getInventoryHeight() * item->getRules()->getInventoryWidth();
		if (freeSlots < size)
		{
			return false;
		}
	}

	if (pickUpWeaponsMoreActively)
	{
		// Note: always true, the item must have passed this test already in surveyItems()
		return worthToTake > 0;
	}

	// return false for any item that we aren't standing directly on top of with an attraction value less than 6 (aka always)
	return (worthToTake - (Position::distance2d(action->actor->getPosition(), item->getTile()->getPosition())*2)) > 5;
}

/**
 * Assesses whether this item is worth trying to pick up, taking into account how many units we see,
 * whether or not the Weapon has ammo, and if we have ammo FOR it,
 * or, if it's ammo, checks if we have the weapon to go with it,
 * assesses the attraction value of the item and compares it with the distance to the object,
 * then returns false anyway.
 * @param item The item to attempt to take.
 * @param action A pointer to the action being performed.
 * @return false.
 */
bool BattlescapeGame::worthTaking_r2(BattleItem* item, BattleAction *action, bool pickUpWeaponsMoreActively)
{
	int worthToTake = 0;

	// don't even think about making a move for that gun if you can see a target, for some reason
	// (maybe this should check for enemies spotting the tile the item is on?)
	if (action->actor->getVisibleUnits()->empty() || pickUpWeaponsMoreActively)
	{
		// retrieve an insignificantly low value from the ruleset.
		worthToTake = item->getRules()->getAttraction();

		// it's always going to be worth while to try and take a blaster launcher, apparently
		if (item->getRules()->getBattleType() == BT_FIREARM && item->getCurrentWaypoints() == 0)
		{
			// we only want weapons that HAVE ammo, or weapons that we have ammo FOR
			bool ammoFound = true;
			if (!item->haveAnyAmmo())
			{
				ammoFound = false;
				for (const auto* bi : *action->actor->getInventory())
				{
					if (bi->getRules()->getBattleType() == BT_AMMO)
					{
						if (item->getRules()->getSlotForAmmo(bi->getRules()) != -1)
						{
							ammoFound = true;
							break;
						}
					}
				}
			}
			if (!ammoFound)
			{
				return false;
			}
		}

		if (item->getRules()->getBattleType() == BT_AMMO)
		{
			// similar to the above, but this time we're checking if the ammo is suitable for a weapon we have.
			bool weaponFound = false;
			for (const auto* bi : *action->actor->getInventory())
			{
				if (bi->getRules()->getBattleType() == BT_FIREARM)
				{
					if (bi->getRules()->getSlotForAmmo(item->getRules()) != -1)
					{
						weaponFound = true;
						break;
					}
				}
			}
			if (!weaponFound)
			{
				return false;
			}
		}
	}

	// The room is asked of the real inventory (canTakeItem, takeItem), not counted here as 25 slots less the items' areas

	if (pickUpWeaponsMoreActively)
	{
		// Note: always true, the item must have passed this test already in surveyItems()
		return worthToTake > 0;
	}

	// return false for any item that we aren't standing directly on top of with an attraction value less than 6 (aka always)
	return (worthToTake - (Position::distance2d(action->actor->getPosition(), item->getTile()->getPosition())*2)) > 5;
}


/**
 * Picks the item up from the ground.
 *
 * At this point we've decided it's worth our while to grab this item, so we try to do just that.
 * First we check to make sure we have time units, then that we have space (using horrifying logic)
 * then we attempt to actually recover the item.
 * @param item The item to attempt to take.
 * @param action A pointer to the action being performed.
 * @return 0 if successful, 1 for no TUs, 2 for not enough room, 3 for "won't fit" and -1 for "something went horribly wrong".
 */
int BattlescapeGame::takeItemFromGround(BattleItem* item, BattleAction *action)
{
	if (AiProbe::r2Foe(action->actor))
	{
		return takeItemFromGround_r2(item, action);
	}
	const int success = 0;
	const int notEnoughTimeUnits = 1;
	const int notEnoughSpace = 2;
	const int couldNotFit = 3;
	int freeSlots = 25;

	// make sure we have time units
	if (action->actor->getTimeUnits() < 6)
	{
		return notEnoughTimeUnits;
	}
	else
	{
		// check to make sure we have enough space by checking all the sizes of items in our inventory
		for (const auto* bi : *action->actor->getInventory())
		{
			freeSlots -= bi->getRules()->getInventoryHeight() * bi->getRules()->getInventoryWidth();
		}
		if (freeSlots < item->getRules()->getInventoryHeight() * item->getRules()->getInventoryWidth())
		{
			return notEnoughSpace;
		}
		else
		{
			// check that the item will fit in our inventory, and if so, take it
			if (takeItem(item, action))
			{
				return success;
			}
			else
			{
				return couldNotFit;
			}
		}
	}
}

/**
 * Picks the item up from the ground.
 *
 * At this point we've decided it's worth our while to grab this item, so we try to do just that.
 * First we check to make sure we have time units, then that we have space (using horrifying logic)
 * then we attempt to actually recover the item.
 * @param item The item to attempt to take.
 * @param action A pointer to the action being performed.
 * @return 0 if successful, 1 for no TUs, 2 for not enough room, 3 for "won't fit" and -1 for "something went horribly wrong".
 */
int BattlescapeGame::takeItemFromGround_r2(BattleItem* item, BattleAction *action)
{
	const int success = 0;
	const int notEnoughTimeUnits = 1;
	const int couldNotFit = 3;

	// make sure we have time units
	if (action->actor->getTimeUnits() < 6)
	{
		return notEnoughTimeUnits;
	}
	else
	{
		// takeItem() is the test of room; the count of 25 slots less the items' areas (answer 2) is gone
		// check that the item will fit in our inventory, and if so, take it
		if (takeItem(item, action))
		{
			return success;
		}
		else
		{
			return couldNotFit;
		}
	}
}

/**
 * Tries to find an item and pick it up if possible.
 * @return True if an item was picked up, false otherwise.
 */
/// BattleUnit::fitItemToInventory without the placement - the same tests, nothing moved.
static bool fitsSection(BattleUnit *unit, const RuleInventory *slot, BattleItem *item)
{
	auto rule = item->getRules();
	if (rule->canBePlacedIntoInventorySection(slot) == false)
	{
		return false;
	}
	if (slot->getType() == INV_HAND)
	{
		return !Inventory::overlapItems(unit, item, slot);
	}
	if (slot->getType() == INV_SLOT)
	{
		for (const RuleSlot &rs : *slot->getSlots())
		{
			if (!Inventory::overlapItems(unit, item, slot, rs.x, rs.y) && slot->fitItemInSlot(rule, rs.x, rs.y))
			{
				return true;
			}
		}
	}
	return false;
}

/// Would takeItem() place this item, were the unit on its tile with the time units for it?
/// The same switch as takeItem(), the same sections, the placement test above; the cost in time units is left to takeItem.
static bool canTakeItem(Mod *mod, BattleUnit *unit, BattleItem *item)
{
	auto* rightWeapon = unit->getRightHandWeapon();
	auto* leftWeapon = unit->getLeftHandWeapon();
	auto canReload = [&](BattleItem *weapon)
	{
		if (weapon && weapon->isWeaponWithAmmo() && !weapon->haveAllAmmo())
		{
			int slot = weapon->getRules()->getSlotForAmmo(item->getRules());
			return slot != -1 && !weapon->getAmmoForSlot(slot);
		}
		return false;
	};
	switch (item->getRules()->getBattleType())
	{
	case BT_AMMO:
		return canReload(rightWeapon) || canReload(leftWeapon) || fitsSection(unit, mod->getInventoryBelt(), item);
	case BT_GRENADE:
	case BT_PROXIMITYGRENADE:
		return fitsSection(unit, mod->getInventoryBelt(), item);
	case BT_FIREARM:
	case BT_MELEE:
		return !rightWeapon && fitsSection(unit, mod->getInventoryRightHand(), item);
	case BT_MEDIKIT:
	case BT_SCANNER:
		return fitsSection(unit, mod->getInventoryBackpack(), item);
	case BT_MINDPROBE:
		return !leftWeapon && fitsSection(unit, mod->getInventoryLeftHand(), item);
	default:
		return false;
	}
}

/**
 * findItem() with the same rules of attraction and worth, but
 * - every candidate is tried in the order of its worth, not only the first one;
 * - a candidate takeItem() could not place is refused before the walk (canTakeItem);
 * - the route is checked before the walk (six searches at most), a candidate with no route is remembered for this unit
 *   until the side's turn ends;
 * - a tile that cannot be entered or reached is not marked as dangerous (that mark is read by escape, ambush, patrol and blast code).
 */
bool BattlescapeGame::findItemChecked(BattleAction *action, bool pickUpWeaponsMoreActively, bool& walkToItem)
{
	BattleUnit *unit = action->actor;
	Mod *mod = _parentState->getGame()->getMod();
	noItemSync(_save);
	std::vector<std::pair<int, BattleItem*> > cands;
	for (auto* bi : *_save->getItems())
	{
		if (bi->isOwnerIgnored() || !bi->getRules()->getAttraction() || !(bi->getTurnFlag() || pickUpWeaponsMoreActively))
		{
			continue;
		}
		// 091 (stand): an item that needs psi skill is no candidate for a unit without it - canUseWeapon() refuses it
		// (psiRequired, psiSkill <= 0); dropped before the ranking, it cannot push a usable item out of first place
		if (bi->getRules()->isPsiRequired() && unit->getBaseStats()->psiSkill <= 0)
		{
			continue;
		}
		if (bi->getSlot() && bi->getSlot()->getType() == INV_GROUND && bi->getTile() && !itemTileOut(_save, bi->getTile()))
		{
			int worth = bi->getRules()->getAttraction() / ((Position::distance2d(unit->getPosition(), bi->getTile()->getPosition()) * 2) + 1);
			if (worth > 0)
			{
				cands.push_back(std::make_pair(worth, bi));
			}
		}
	}
	std::stable_sort(cands.begin(), cands.end(), [](const std::pair<int, BattleItem*> &a, const std::pair<int, BattleItem*> &b) { return a.first > b.first; });
	int routes = 0;
	for (auto& c : cands)
	{
		BattleItem *item = c.second;
		Tile *tile = item->getTile();
		const std::pair<int, int> memo = std::make_pair(unit->getId(), _save->getTileIndex(tile->getPosition()));
		bool refused = false;
		bool taken = false;
		if (tile->getTUCost(O_OBJECT, unit->getMovementType()) == 255) refused = true; // cannot be entered
		else if (noItemRoutes.count(memo)) refused = true; // no route was found this turn
		else if (!worthTaking(item, action, pickUpWeaponsMoreActively)) refused = true;
		else if (!canTakeItem(mod, unit, item)) refused = true; // takeItem() would not place it
		else if (tile->getPosition() == unit->getPosition())
		{
			if (takeItemFromGround(item, action) == 0)
			{
				taken = true;
			}
			else
			{
				refused = true;
			}
		}
		else if (tile->getUnit() && !tile->getUnit()->isOut()) refused = true; // occupied
		else if (routes >= 6) refused = true; // the budget of searches is spent
		else
		{
			++routes;
			_save->getPathfinding()->calculate(unit, tile->getPosition(), BAM_NORMAL);
			const bool route = _save->getPathfinding()->getStartDirection() != -1;
			_save->getPathfinding()->abortPath();
			if (!route)
			{
				noItemRoutes.insert(memo);
				refused = true;
			}
		}
		if (refused)
		{
			continue;
		}
		if (taken)
		{
			if (!item->haveAnyAmmo())
			{
				unit->reloadAmmo();
			}
			if (item->getGlow())
			{
				_save->getTileEngine()->calculateLighting(LL_ITEMS, unit->getPosition());
				_save->getTileEngine()->calculateFOV(unit->getPosition(), item->getVisibilityUpdateRange(), false);
			}
			return true;
		}
		action->target = tile->getPosition();
		action->type = BA_WALK;
		walkToItem = true;
		if (pickUpWeaponsMoreActively)
		{
			action->finalAction = false;
			action->desperate = false;
			unit->setHiding(false);
		}
		// step 6 I3 (L2S6): the enemy's walk to the item starts from a fresh decision's flags (all five, as "096" does on the
		// think after a pick-up) - no run, kneel or final facing of the decision it replaces is carried into it
		if (unit->getFaction() == FACTION_HOSTILE
			&& (action->desperate || action->finalAction || action->run || action->kneel || action->finalFacing != -1))
		{
			action->desperate = false;
			action->finalAction = false;
			action->run = false;
			action->kneel = false;
			action->finalFacing = -1;
		}
		return false;
	}
	return false;
}


/**
 * Tries to fit an item into the unit's inventory, return false if you can't.
 * @param item The item to attempt to take.
 * @param action A pointer to the action being performed.
 * @return Whether or not the item was successfully retrieved.
 */
bool BattlescapeGame::takeItem(BattleItem* item, BattleAction *action)
{
	bool placed = false;
	Mod *mod = _parentState->getGame()->getMod();
	auto* rightWeapon = action->actor->getRightHandWeapon();
	auto* leftWeapon = action->actor->getLeftHandWeapon();
	auto* unit = action->actor;

	auto reloadWeapon = [&unit](BattleItem* weapon, BattleItem* i)
	{
		if (weapon && weapon->isWeaponWithAmmo() && !weapon->haveAllAmmo())
		{
			int slot = weapon->getRules()->getSlotForAmmo(i->getRules());
			if (slot != -1)
			{
				BattleActionCost cost{ unit };
				cost.Time += Mod::EXTENDED_ITEM_RELOAD_COST ? i->getMoveToCost(weapon->getSlot()) : 0;
				cost.Time += weapon->getRules()->getTULoad(slot);
				if (cost.haveTU() && !weapon->getAmmoForSlot(slot))
				{
					weapon->setAmmoForSlot(slot, i);
					cost.spendTU();
					return true;
				}
			}
		}
		return false;
	};

	auto equipItem = [&unit](RuleInventory *slot, BattleItem* i)
	{
		BattleActionCost cost{ unit };
		cost.Time += i->getMoveToCost(slot);
		if (cost.haveTU() && unit->fitItemToInventory(slot, i))
		{
			cost.spendTU();
			return true;
		}
		return false;
	};

	switch (item->getRules()->getBattleType())
	{
	case BT_AMMO:
		// find equipped weapons that can be loaded with this ammo
		if (reloadWeapon(rightWeapon, item))
		{
			placed = true;
		}
		else if (reloadWeapon(leftWeapon, item))
		{
			placed = true;
		}
		else
		{
			placed = equipItem(mod->getInventoryBelt(), item);
		}
		break;
	case BT_GRENADE:
	case BT_PROXIMITYGRENADE:
		placed = equipItem(mod->getInventoryBelt(), item);
		break;
	case BT_FIREARM:
	case BT_MELEE:
		if (!rightWeapon)
		{
			placed = equipItem(mod->getInventoryRightHand(), item);
		}
		break;
	case BT_MEDIKIT:
	case BT_SCANNER:
		placed = equipItem(mod->getInventoryBackpack(), item);
		break;
	case BT_MINDPROBE:
		if (!leftWeapon)
		{
			placed = equipItem(mod->getInventoryLeftHand(), item);
		}
		break;
	default: break;
	}
	return placed;
}

/**
 * The careful bot's own search: surveyItems ranks by attraction, so junk outranks a gun, and worthTaking
 * counts 25 free slots, which a Piratez soldier never has - the gun a panic or a faint dropped at its feet stayed there.
 * Here only what makes the unit armed again: a loaded firearm (its right hand free), or ammo for a gun in its hands;
 * the nearest within 8 tiles, on a tile no one else stands on. takeItem itself checks the room and the time units.
 * @param action The unit's action; becomes a walk to the item when it lies elsewhere.
 * @param walkToItem Set when the action is that walk.
 * @return Whether an item was taken.
 */
bool BattlescapeGame::findBotWeapon(BattleAction *action, bool &walkToItem)
{
	BattleUnit *unit = action->actor;
	auto *right = unit->getRightHandWeapon();
	auto *left = unit->getLeftHandWeapon();
	auto fitsHands = [&](const RuleItem *ammo)
	{
		for (auto *w : { right, left })
		{
			if (w && w->isWeaponWithAmmo() && !w->haveAnyAmmo() && w->getRules()->getSlotForAmmo(ammo) != -1)
			{
				return true;
			}
		}
		return false;
	};
	BattleItem *best = nullptr;
	int bestDist = 9;
	for (auto *bi : *_save->getItems())
	{
		Tile *tile = bi->getTile();
		if (bi->isOwnerIgnored() || !bi->getSlot() || bi->getSlot()->getType() != INV_GROUND || !tile || tile->getDangerous())
		{
			continue;
		}
		const int dist = Position::distance2d(unit->getPosition(), tile->getPosition());
		if (dist >= bestDist || tile->getPosition().z != unit->getPosition().z)
		{
			continue;
		}
		const bool useful = bi->getRules()->getBattleType() == BT_FIREARM
			? !right && bi->haveAnyAmmo()
			: bi->getRules()->getBattleType() == BT_AMMO && fitsHands(bi->getRules());
		if (!useful || (tile->getUnit() && tile->getUnit() != unit && !tile->getUnit()->isOut()))
		{
			continue;
		}
		best = bi;
		bestDist = dist;
	}
	if (!best)
	{
		return false;
	}
	if (best->getTile()->getPosition() == unit->getPosition())
	{
		if (!takeItem(best, action))
		{
			best->getTile()->setDangerous(true); // no room or no time units: not again this turn
			return false;
		}
		if (best->getGlow())
		{
			_save->getTileEngine()->calculateLighting(LL_ITEMS, unit->getPosition());
			_save->getTileEngine()->calculateFOV(unit->getPosition(), best->getVisibilityUpdateRange(), false);
		}
		return true;
	}
	action->target = best->getTile()->getPosition();
	action->type = BA_WALK;
	action->finalAction = false;
	action->desperate = false;
	walkToItem = true;
	return false;
}

/**
 * Returns the action type that is reserved.
 * @return The type of action that is reserved.
 */
BattleActionType BattlescapeGame::getReservedAction()
{
	return _save->getTUReserved();
}

bool BattlescapeGame::isSurrendering(BattleUnit* bu)
{
	// if we already decided to surrender this turn, don't change our decision (until next turn)
	if (bu->isSurrendering())
	{
		return true;
	}

	int surrenderMode = getMod()->getSurrenderMode();

	// auto-surrender (e.g. units, which won't fight without their masters/controllers)
	if (surrenderMode > 0 && bu->getUnitRules()->autoSurrender())
	{
		bu->setSurrendering(true);
		return true;
	}

	// surrender under certain conditions
	if (surrenderMode == 0)
	{
		// turned off, no surrender
	}
	else if (surrenderMode == 1)
	{
		// all remaining enemy units can surrender and want to surrender now
		if (bu->getUnitRules()->canSurrender() && (bu->getStatus() == STATUS_PANICKING || bu->getStatus() == STATUS_BERSERK))
		{
			bu->setSurrendering(true);
		}
	}
	else if (surrenderMode == 2)
	{
		// all remaining enemy units can surrender and want to surrender now or wanted to surrender in the past
		if (bu->getUnitRules()->canSurrender() && bu->wantsToSurrender())
		{
			bu->setSurrendering(true);
		}
	}
	else if (surrenderMode == 3)
	{
		// all remaining enemy units have empty hands and want to surrender now or wanted to surrender in the past
		if (!bu->getLeftHandWeapon() && !bu->getRightHandWeapon() && bu->wantsToSurrender())
		{
			bu->setSurrendering(true);
		}
	}

	return bu->isSurrendering();
}

/**
 * Tallies the living units in the game and, if required, converts units into their spawn unit.
 */
BattlescapeTally BattlescapeGame::tallyUnits()
{
	BattlescapeTally tally = { };

	for (auto* bu : *_save->getUnits())
	{
		//TODO: add handling of stunned units for display purposes in AbortMissionState
		if (!bu->isOut() && (!bu->isOutThresholdExceed() || (bu->getUnitRules() && bu->getUnitRules()->getSpawnUnit())))
		{
			if (bu->getOriginalFaction() == FACTION_HOSTILE)
			{
				if (Options::allowPsionicCapture && bu->getFaction() == FACTION_PLAYER && bu->getCapturable())
				{
					// don't count psi-captured units
				}
				else if (isSurrendering(bu) && bu->getCapturable())
				{
					// don't count surrendered units
				}
				else
				{
					tally.liveAliens++;
				}
			}
			else if (bu->getOriginalFaction() == FACTION_PLAYER)
			{
				if (bu->isSummonedPlayerUnit())
				{
					if (bu->isVIP())
					{
						// used only for display purposes in AbortMissionState
						// count only player-controlled VIPs, not civilian VIPs!
						if (bu->isInExitArea(START_POINT))
						{
							tally.vipInEntrance++;
						}
						else if (bu->isInExitArea(END_POINT))
						{
							if (bu->isBannedInNextStage())
							{
								// this guy would (theoretically) go into timeout
								tally.vipInField++;
							}
							else
							{
								tally.vipInExit++;
							}
						}
						else
						{
							tally.vipInField++;
						}
					}
					continue;
				}

				if (bu->isInExitArea(START_POINT))
				{
					tally.inEntrance++;
				}
				else if (bu->isInExitArea(END_POINT))
				{
					if (bu->isBannedInNextStage())
					{
						// this guy will go into timeout
						tally.inField++;
					}
					else
					{
						tally.inExit++;
					}
				}
				else
				{
					tally.inField++;
				}

				if (bu->getFaction() == FACTION_PLAYER)
				{
					tally.liveSoldiers++;
				}
				else
				{
					tally.liveAliens++;
				}
			}
		}
	}

	return tally;
}

bool BattlescapeGame::convertInfected()
{
	bool retVal = false;
	std::vector<BattleUnit*> forTransform;
	for (auto* bu : *_save->getUnits())
	{
		if (!bu->isOutThresholdExceed() && bu->getRespawn())
		{
			retVal = true;
			bu->setRespawn(false);
			if (Options::battleNotifyDeath && bu->getFaction() == FACTION_PLAYER)
			{
				Game *game = _parentState->getGame();
				game->pushState(new InfoboxState(game->getLanguage()->getString("STR_HAS_BEEN_KILLED", bu->getGender()).arg(bu->getName(game->getLanguage()))));
			}

			forTransform.push_back(bu);
		}
	}

	for (auto* bu : forTransform)
	{
		convertUnit(bu);
	}
	return retVal;
}

/**
 * Sets the kneel reservation setting.
 * @param reserved Should we reserve an extra 4 TUs to kneel?
 */
void BattlescapeGame::setKneelReserved(bool reserved)
{
	_save->setKneelReserved(reserved);
}

/**
 * Gets the kneel reservation setting.
 * @return Kneel reservation setting.
 */
bool BattlescapeGame::getKneelReserved() const
{
	return _save->getKneelReserved();
}

/**
 * Checks if a unit has moved next to a proximity grenade.
 * Checks one tile around the unit in every direction.
 * For a large unit we check every tile it occupies.
 * @param unit Pointer to a unit.
 * @return 2 if a proximity grenade was triggered, 1 if light was changed.
 */
int BattlescapeGame::checkForProximityGrenades(BattleUnit *unit)
{
	if (_save->isPreview())
	{
		return 0;
	}

	// death trap?
	Tile* deathTrapTile = nullptr;
	for (int sx = 0; sx < unit->getArmor()->getSize(); sx++)
	{
		for (int sy = 0; sy < unit->getArmor()->getSize(); sy++)
		{
			Tile* t = _save->getTile(unit->getPosition() + Position(sx, sy, 0));
			if (!deathTrapTile && t && t->getFloorSpecialTileType() >= DEATH_TRAPS)
			{
				deathTrapTile = t;
			}
		}
	}
	if (deathTrapTile)
	{
		std::ostringstream ss;
		ss << "STR_DEATH_TRAP_" << deathTrapTile->getFloorSpecialTileType();
		auto* deathTrapRule = getMod()->getItem(ss.str());
		if (deathTrapRule &&
			deathTrapRule->isTargetAllowed(unit->getOriginalFaction(), FACTION_PLAYER) && // FACTION_PLAYER for backward compatibility reasons
			(deathTrapRule->getBattleType() == BT_PROXIMITYGRENADE || deathTrapRule->getBattleType() == BT_MELEE))
		{
			BattleItem* deathTrapItem = nullptr;
			for (auto* item : *deathTrapTile->getInventory())
			{
				if (item->getRules() == deathTrapRule)
				{
					deathTrapItem = item;
					break;
				}
			}
			if (!deathTrapItem)
			{
				deathTrapItem = _save->createItemForTile(deathTrapRule, deathTrapTile);
			}
			if (deathTrapRule->getBattleType() == BT_PROXIMITYGRENADE)
			{
				deathTrapItem->setFuseTimer(0);
				Position p = deathTrapTile->getPosition().toVoxel() + Position(8, 8, deathTrapTile->getTerrainLevel());
				statePushNext(new ExplosionBState(this, p, BattleActionAttack::GetBeforeShoot(BA_TRIGGER_PROXY_GRENADE, nullptr, deathTrapItem)));
				return 2;
			}
			else if (deathTrapRule->getBattleType() == BT_MELEE)
			{
				Position p = deathTrapTile->getPosition().toVoxel() + Position(8, 8, 12);
				// EXPERIMENTAL: terrainMeleeTilePart = 4 (V_UNIT); no attacker
				statePushNext(new ExplosionBState(this, p, BattleActionAttack::GetBeforeShoot(BA_HIT, nullptr, deathTrapItem), nullptr, false, 0, 0, 4));
				return 2;
			}
		}
	}

	bool exploded = false;
	bool glow = false;
	int size = unit->getArmor()->getSize() + 1;
	for (int tx = -1; tx < size; tx++)
	{
		for (int ty = -1; ty < size; ty++)
		{
			Tile *t = _save->getTile(unit->getPosition() + Position(tx,ty,0));
			if (t)
			{
				std::vector<BattleItem*> forRemoval;
				for (BattleItem *item : *t->getInventory())
				{
					const RuleItem *ruleItem = item->getRules();
					bool g = item->getGlow();
					if (item->fuseProximityEvent())
					{
						if (ruleItem->getBattleType() == BT_GRENADE || ruleItem->getBattleType() == BT_PROXIMITYGRENADE)
						{
							Position p = t->getPosition().toVoxel() + Position(8, 8, t->getTerrainLevel());
							statePushNext(new ExplosionBState(this, p, BattleActionAttack::GetBeforeShoot(BA_TRIGGER_PROXY_GRENADE, nullptr, item)));
							exploded = true;
						}
						else
						{
							forRemoval.push_back(item);
							if (g)
							{
								glow = true;
							}
						}
					}
					else
					{
						if (g != item->getGlow())
						{
							glow = true;
						}
					}
				}
				for (BattleItem *item : forRemoval)
				{
					_save->removeItem(item);
				}
			}
		}
	}
	return exploded ? 2 : glow ? 1 : 0;
}

/**
 * Cleans up all the deleted states.
 */
void BattlescapeGame::cleanupDeleted()
{
	for (auto* bs : _deleted)
	{
		delete bs;
	}
	_deleted.clear();
}

/**
 * Gets the depth of the battlescape.
 * @return the depth of the battlescape.
 */
int BattlescapeGame::getDepth() const
{
	return _save->getDepth();
}

/**
 * Play sound on battlefield (with direction).
 */
void BattlescapeGame::playSound(int sound, const Position &pos)
{
	if (sound != Mod::NO_SOUND)
	{
		_parentState->getGame()->getMod()->getSoundByDepth(_save->getDepth(), sound)->play(-1, _parentState->getMap()->getSoundAngle(pos));
	}
}

/**
 * Play sound on battlefield.
 */
void BattlescapeGame::playSound(int sound)
{
	if (sound != Mod::NO_SOUND)
	{
		_parentState->getGame()->getMod()->getSoundByDepth(_save->getDepth(), sound)->play();
	}
}

/**
 * Play unit response sound on battlefield.
 */
void BattlescapeGame::playUnitResponseSound(BattleUnit *unit, int type)
{
	if (!getMod()->getEnableUnitResponseSounds())
		return;

	if (!Options::oxceEnableUnitResponseSounds)
		return;

	if (!unit)
		return;

	int chance = Mod::UNIT_RESPONSE_SOUNDS_FREQUENCY[type];
	if (chance < 100 && RNG::seedless(0, 99) >= chance)
	{
		return;
	}

	std::vector<int> sounds;
	if (type == 0)
		sounds = unit->getSelectUnitSounds();
	else if (type == 1)
		sounds = unit->getStartMovingSounds();
	else if (type == 2)
		sounds = unit->getSelectWeaponSounds();
	else if (type == 3)
		sounds = unit->getAnnoyedSounds();

	int sound = -1;
	if (!sounds.empty())
	{
		if (sounds.size() > 1)
			sound = sounds[RNG::seedless(0, sounds.size() - 1)];
		else
			sound = sounds.front();
	}

	if (sound != Mod::NO_SOUND)
	{
		if (!Mix_Playing(4))
		{
			// use fixed channel, so that we can check if the unit isn't already/still talking
			getMod()->getSoundByDepth(_save->getDepth(), sound)->play(4);
		}
	}
}


std::list<BattleState*> BattlescapeGame::getStates()
{
	return _states;
}

/**
 * Ends the turn if auto-end battle is enabled
 * and all mission objectives are completed.
 */
void BattlescapeGame::autoEndBattle()
{
	if (_save->isPreview())
	{
		return;
	}
	if (Options::battleAutoEnd)
	{
		if (_save->getVIPSurvivalPercentage() > 0 && _save->getVIPEscapeType() != ESCAPE_NONE)
		{
			return; // "escort the VIPs" missions don't end when all aliens are neutralized
		}
		bool end = false;
		bool askForConfirmation = false;
		if (_save->getObjectiveType() == MUST_DESTROY)
		{
			end = _save->allObjectivesDestroyed();
		}
		else
		{
			BattlescapeTally tally = tallyUnits();
			end = (tally.liveAliens == 0 || tally.liveSoldiers == 0);
			if (tally.liveAliens == 0)
			{
				_allEnemiesNeutralized = true; // remember that all aliens were neutralized (and the battle should end no matter what)
				askForConfirmation = true;
			}
		}
		if (end)
		{
			_save->setSelectedUnit(0);
			cancelAllActions();
			requestEndTurn(askForConfirmation);
		}
	}
}

}
