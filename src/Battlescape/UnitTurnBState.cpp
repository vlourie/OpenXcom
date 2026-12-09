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

#include "UnitTurnBState.h"
#include "AiProbe.h"
#include "TileEngine.h"
#include "Map.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "BattlescapeGame.h"
#include "../Mod/Mod.h"
#include "../Engine/Sound.h"
#include "../Engine/Options.h"
#include "../Engine/HdGentle.h"

namespace OpenXcom
{

/**
 * Would kneeling take away the line of fire the shot has standing?
 * A query only: no RNG, no state. True only for a direct shot at a unit that is hittable now and is not from the lower
 * muzzle (the origin lowered by the difference between the standing and the kneeling height).
 */
static bool kneelLosesLof(BattlescapeGame *parent, BattleAction &action, BattleUnit *unit)
{
	if (action.type != BA_AUTOSHOT && action.type != BA_SNAPSHOT && action.type != BA_AIMEDSHOT)
	{
		return false;
	}
	Tile *targetTile = parent->getSave()->getTile(action.target);
	const int drop = unit->getStandHeight() - unit->getKneelHeight();
	if (!targetTile || !targetTile->getUnit() || drop <= 0)
	{
		return false;
	}
	TileEngine *te = parent->getTileEngine();
	Position origin = te->getOriginVoxel(action, nullptr);
	Position scan;
	if (!te->canTargetUnit(&origin, targetTile, &scan, unit, false))
	{
		return false; // no line standing either: kneeling is not what loses it
	}
	Position low = origin - Position(0, 0, drop);
	return !te->canTargetUnit(&low, targetTile, &scan, unit, false);
}

/**
 * Sets up an UnitTurnBState.
 * @param parent Pointer to the Battlescape.
 * @param action Pointer to an action.
 */
UnitTurnBState::UnitTurnBState(BattlescapeGame *parent, BattleAction action, bool chargeTUs) : BattleState(parent, action), _unit(0), _turret(false), _chargeTUs(chargeTUs)
{

}

/**
 * Deletes the UnitTurnBState.
 */
UnitTurnBState::~UnitTurnBState()
{

}

/**
 * Initializes the state.
 */
void UnitTurnBState::init()
{
	_unit = _action.actor;
	if (_unit->isOut())
	{
		_parent->popState();
		return;
	}
	_action.clearTU();
	if (_unit->getFaction() == FACTION_PLAYER)
		_parent->setStateInterval(HdGentle::xcomSpeed());
	else
		_parent->setStateInterval(HdGentle::alienSpeed());

	// if the unit has a turret and we are turning during targeting, then only the turret turns
	_turret = _unit->getTurretType() != -1 && (_action.targeting || _action.strafe);

	_unit->lookAt(_action.target, _turret);

	if (_chargeTUs && _unit->getStatus() != STATUS_TURNING)
	{
		if (_action.type == BA_NONE)
		{
			// try to open a door
			int door = _parent->getTileEngine()->unitOpensDoor(_unit, true);
			if (door == 0)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::DOOR_OPEN)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition())); // normal door
			}
			if (door == 1)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::SLIDING_DOOR_OPEN)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition())); // ufo door
			}
			if (door == 4)
			{
				_action.result = "STR_NOT_ENOUGH_TIME_UNITS";
			}
		}
		// R2: the kneel asked with an enemy's shot was done only at the end of a turn, so the same order knelt or not by where the
		// unit happened to look. Facing the target already, it kneels here - the same cost, view update and reaction check - if
		// the shot stays affordable after it
		if (_action.kneel && _action.type != BA_NONE && AiProbe::r2Foe(_unit)
			&& !_unit->isFloating() && !_unit->isKneeled())
		{
			BattleAction kneel;
			kneel.type = BA_KNEEL;
			kneel.actor = _unit;
			kneel.Time = _unit->getKneelChangeCost();
			const int shotTu = _action.weapon ? BattleActionCost(_action.type, _unit, _action.weapon).Time : 0;
			if (_unit->getTimeUnits() >= kneel.Time + shotTu && !kneelLosesLof(_parent, _action, _unit) && kneel.spendTU())
			{
				_unit->kneel(true);
				_parent->getTileEngine()->calculateFOV(_unit->getPosition(), 1, false);
				_parent->getTileEngine()->checkReactionFire(_unit, kneel);
			}
		}
		_parent->popState();
	}
}

/**
 * Runs state functionality every cycle.
 */
void UnitTurnBState::think()
{
	const int tu = _chargeTUs ? (_turret ? 1 :_unit->getTurnCost()) : 0;

	if (_chargeTUs && _unit->getFaction() == _parent->getSave()->getSide() && _parent->getPanicHandled() && !_action.targeting && !_parent->checkReservedTU(_unit, tu, 0))
	{
		_unit->abortTurn();
		_parent->popState();
		return;
	}

	if (_unit->spendTimeUnits(tu))
	{
		size_t unitSpotted = _unit->getUnitsSpottedThisTurn().size();
		_unit->turn(_turret);
		_parent->getTileEngine()->calculateFOV(_unit);
		if (_chargeTUs && _unit->getFaction() == _parent->getSave()->getSide() && _parent->getPanicHandled() && _action.type == BA_NONE && _unit->getUnitsSpottedThisTurn().size() > unitSpotted)
		{
			_unit->abortTurn();
			_parent->popState();
		}
		else if (_unit->getStatus() == STATUS_STANDING)
		{
			_parent->popState();

			// R2: the enemy's kneel is not allowed to take the TU the shot it prepares needs
			bool kneelFits = true;
			if (_action.kneel && _action.weapon && _action.type != BA_NONE && AiProbe::r2Foe(_unit))
			{
				kneelFits = _unit->getTimeUnits() >= _unit->getKneelChangeCost() + BattleActionCost(_action.type, _unit, _action.weapon).Time;
				if (kneelFits && !_unit->isFloating() && !_unit->isKneeled() && kneelLosesLof(_parent, _action, _unit))
				{
					kneelFits = false;
				}
			}
			if (_action.kneel && !_unit->isFloating() && !_unit->isKneeled() && kneelFits)
			{
				BattleAction kneel;
				kneel.type = BA_KNEEL;
				kneel.actor = _unit;
				kneel.Time = _unit->getKneelChangeCost();
				if (kneel.spendTU())
				{
					_unit->kneel(!_unit->isKneeled());
					// kneeling or standing up can reveal new terrain or units. I guess.
					_parent->getTileEngine()->calculateFOV(_unit->getPosition(), 1, false); //Update unit FOV for everyone through this position, skip tiles.
					_parent->getTileEngine()->checkReactionFire(_unit, kneel);
				}
			}
		}
	}
	else if (_parent->getPanicHandled())
	{
		_action.result = "STR_NOT_ENOUGH_TIME_UNITS";
		_unit->abortTurn();
		_parent->popState();
	}
}

/**
 * Unit turning cannot be cancelled.
 */
void UnitTurnBState::cancel()
{
}

}
