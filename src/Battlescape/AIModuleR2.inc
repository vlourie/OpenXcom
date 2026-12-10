/*
 * AIModuleR2.inc - the enemy's AI of the tested line (stand L2M4: steps 1-7 FAIR, H10, I1, N4, H5; Vitali 09.12),
 * the BetterAI row R2 (Options::oxceBetterAiFoe). Included at the end of AIModule.cpp, inside namespace OpenXcom.
 * A function AIModule::NAME the line changed has its body here as NAME_r2: the base body calls it first thing when
 * foeFix() (the row on, the unit hostile). The functions the line added are here as they were. With the row off
 * nothing here runs.
 */

/// The voxel the planner validates a throw at this tile for - the execution's own point
/// (TileEngine::getThrowTargetVoxel, shared with Projectile::calculateThrow). Pure getters, no RNG.
static Position plannerThrowVoxel(SavedBattleGame *save, Position target)
{
	return save->getTileEngine()->getThrowTargetVoxel(target);
}

/**
 * Resets the unsaved AI state.
 */
void AIModule::reset_r2()
{
	// these variables are not saved in save() and also not initiated in think()
	_escapeTUs = 0; _escapeEnergy = 0;
	_ambushTUs = 0;

	// temp counter to prevent infinite loops, reset every turn
	_walkAbortCounter = 0;

	// step 5 H12 (L2S5): "a psi action this round" ends with the round - a psi action that ended the enemy's turn no longer
	// forbids the first one of its next turn (think() clears it only on a decision without psi)
	if (foeFix() && _didPsi)
	{
		_didPsi = false;
	}
}

/**
 * Step 5 G2 (L2S5): the executor begins this unit's throw at the cell - the unit's tile and the cell are kept for throwFailed.
 */
void AIModule::throwStart(Position at)
{
	_thrFrom = _unit->getPosition();
	_thrAt = at;
	_thrTurn = unitTurn();
}

/**
 * Step 5 G2 (L2S5): the executor refused the throw it began (validThrowRange, or calculateThrow found no arc that lands). From the
 * same tile at the same cell it fails the same way: the enemy does not plan it again this unit-turn.
 */
void AIModule::throwFailed()
{
	if (!foeFix() || _thrTurn != unitTurn())
	{
		return;
	}
	if (_thrFailTurn != unitTurn())
	{
		_thrFailTurn = unitTurn();
		_thrFails.clear();
	}
	_thrFails.push_back(std::make_pair(_thrFrom, _thrAt));
}

/**
 * Step 5 G2 (L2S5): did the executor refuse a throw at this cell from the unit's tile this unit-turn.
 */
bool AIModule::throwFailedHere(Position at) const
{
	if (_thrFailTurn != unitTurn())
	{
		return false;
	}
	for (const auto &f : _thrFails)
	{
		if (f.first == _unit->getPosition() && f.second == at)
		{
			return true;
		}
	}
	return false;
}

/**
 * Mindless charge strategy. For mindless units.
 * Consists of running around and charging nearest visible enemy.
 * @param action (possible) AI action to execute after thinking is done.
 */
void AIModule::dont_think_r2(BattleAction *action)
{
	// See think()
	if (_targetFaction == _unit->getFaction())
	{
		_targetFaction = _unit->getFaction() == FACTION_HOSTILE ? FACTION_PLAYER : FACTION_HOSTILE;
	}
	_melee = false;
	action->weapon = _unit->getUtilityWeapon(BT_MELEE);

	if (_traceAI)
	{
		Log(LOG_INFO) << "LEEROY: Unit " << _unit->getId() << " of type " << _unit->getType() << " is Leeroy...";
	}
	if (action->weapon)
	{
		if (action->weapon->getRules()->getBattleType() == BT_MELEE)
		{
			if (_save->canUseWeapon(action->weapon, _unit, false, BA_HIT))
			{
				_melee = true;
			}
		}
		else
		{
			action->weapon = 0;
		}
	}

	bool canRun = _melee && _unit->getArmor()->allowsRunning(false) && _unit->getEnergy() > _unit->getBaseStats()->stamina * 0.4f;
	int visibleEnemiesToAttack = selectNearestTargetLeeroy(canRun);
	if (_traceAI)
	{
		Log(LOG_INFO) << "LEEROY: visibleEnemiesToAttack: " << visibleEnemiesToAttack << " _melee: " << _melee << (canRun ? " run" : "");
	}
	bool leeroy = (visibleEnemiesToAttack > 0) && _melee;
	if (leeroy)
	{
		if (_traceAI)
		{
			Log(LOG_INFO) << "LEEROY: LEEROYIN' at someone!";
		}
		const ProbeMark mark = probeMark('x');
		const int rejected = meleeActionLeeroy(canRun);
		probeSlot('x', "leeroy", mark);
		if (rejected > 0 && _aggroTarget == 0)
		{
			// AI2-A1: AI2-A rejected every candidate, so meleeActionLeeroy built nothing and the attack slot still holds the
			// previous decision's action. Upstream never gets here (the target selectNearestTargetLeeroy found stays a candidate):
			// drop that action and take upstream's no-target branch, as if no leeroy target was seen.
			static const bool fix = AiProbe::param("OXCE_AI_LEEROY_STALE_FIX", 1) != 0;
			if (AiProbe::active()) // the bench's line; the player's AI3 (BetterAI) does not write it
			{
				Log(LOG_INFO) << "[AITRACE] {\"ai2a\":\"leeroy_none\",\"rec\":" << AiProbe::nextRec() << ",\"turn\":" << _save->getTurn()
					<< ",\"unit\":" << _unit->getId() << ",\"side\":" << (int)_unit->getFaction() << ",\"rejected\":" << rejected
					<< ",\"stale\":" << (int)_attackAction.type << ",\"stale_to\":[" << _attackAction.target.x << "," << _attackAction.target.y
					<< "," << _attackAction.target.z << "],\"fix\":" << (fix ? 1 : 0) << "}";
			}
			if (fix)
			{
				_attackAction.type = BA_RETHINK;
				leeroy = false;
			}
		}
		if (leeroy)
		{
			action->type = _attackAction.type;
			action->run = _attackAction.run;
			action->target = _attackAction.target;
			// if this is a firepoint action, set our facing.
			action->finalFacing = _attackAction.finalFacing;
			action->updateTU();
		}
	}
	if (!leeroy)
	{
		if (_traceAI)
		{
			Log(LOG_INFO) << "LEEROY: No one to LEEROY!, patrolling...";
		}
		const ProbeMark mark = probeMark('p');
		setupPatrol();
		probeSlot('p', _patrolAction.type == BA_WALK ? "patrol.node" : "patrol.module", mark);
		AiProbe::chosen(_unit, 'p');
		_unit->setCharging(0);
		_reserve = BA_NONE;
		action->type = _patrolAction.type;
		action->target = _patrolAction.target;
		// a charge's choice has no dice to throw again
		endPatrolIfSpent(action, false);
		// step 4 H11 (L2S4): an enemy Leeroy with no patrol node (setupPatrol's BA_RETHINK) ends its selection - the RETHINK only made
		// handleAI think again, with the same answer, up to the action counter, on every pass
		if (foeFix() && action->type == BA_RETHINK)
		{
			action->type = BA_NONE;
			_unit->dontReselect();
		}
	}
	// AI3-IMM (bench): a charge or patrol of an armor that cannot move is the same walk think drops (no dice here, so no retry)
	static const bool immobileNoWalkParam = AiProbe::param("OXCE_AI_IMMOBILE_NO_WALK", 0) != 0;
	const bool immobileNoWalk = foeFix() || immobileNoWalkParam; // step 1 E5 (L2S1): the enemy's by default
	if (immobileNoWalk && action->type == BA_WALK && !_unit->getArmor()->allowsMoving())
	{
		AiProbe::note(_unit, leeroy ? "immobile.nowalk.end l" : "immobile.nowalk.end p");
		action->type = BA_NONE;
	}
}

/**
 * Runs any code the state needs to keep updating every AI cycle.
 * @param action (possible) AI action to execute after thinking is done.
 */
void AIModule::think_r2(BattleAction *action)
{
	_medicTurn = false; // H10 (L2M1): set only by medicHelp's turn, read by handleAI for that action
	// Workaround: AI freeze
	if (_walkAbortCounter > 200)
	{
		_unit->clearTimeUnits();
	}

	// BattleUnit::convertToFaction changes the side and nothing tells the module. The
	// one state that cannot be meant is a unit whose enemy is the side it plays for (a civilian taken over by the hostile
	// side keeps HOSTILE): the enemy is then the opposing side. Every other pairing is left as it was set. No RNG.
	if (_targetFaction == _unit->getFaction())
	{
		_targetFaction = _unit->getFaction() == FACTION_HOSTILE ? FACTION_PLAYER : FACTION_HOSTILE;
	}
	AiProbe::primeSet(-1, 0); // A preparation owed for a throw decided before is void
	action->type = BA_RETHINK;
	action->actor = _unit;
	action->weapon = _unit->getMainHandWeapon(false);
	// The weapon of the higher snap cost goes first, whatever the unit has left now; when it cannot fire a single
	// mode with the time and ammo left and the other hand's gun can, the other one is taken (the shot planner looks at one
	// weapon only). A guided launcher keeps its priority; with a payable mode the choice stays as it was.
	{
		auto payable = [this](BattleItem *w)
		{
			if (!w || w->getRules()->getBattleType() != BT_FIREARM || !w->haveAnyAmmo())
				return false;
			for (BattleActionType bt : { BA_SNAPSHOT, BA_AUTOSHOT, BA_AIMEDSHOT })
			{
				if (w->haveAmmoForActionNow(bt) && BattleActionCost(bt, _unit, w).haveTU())
					return true;
			}
			return false;
		};
		BattleItem *chosen = action->weapon;
		if (chosen && chosen->getRules()->getBattleType() == BT_FIREARM && chosen->getCurrentWaypoints() == 0 && !payable(chosen))
		{
			BattleItem *other = chosen == _unit->getRightHandWeapon() ? _unit->getLeftHandWeapon() : _unit->getRightHandWeapon();
			if (other && other != chosen && payable(other))
			{
				action->weapon = other;
			}
		}
	}
	_patrolWalk = false;
	_patrolRetry = _patrolRetry == 1 ? 2 : 0;
	_immRetry = _immRetry == 1 ? 2 : 0;
	_firepointChosen = false;
	_o4Target = nullptr; // R2 step 4
	_o4Search = false;
	_o4Step = false;
	_fpSuppressedNow = false;
	_ko2FpTarget = _ko2AmbTarget = _ko2FpChosenTarget = 0;
	_ko2FpOld = _ko2AmbOld = _ko2FpRan = _ko2AmbRan = false;
	_ko2FpHits = _ko2AmbHits = 0;
	_ko2WalkTarget = 0;
	_ko2WalkBranch = 0;
	_attackAction.diff = _save->getBattleState()->getGame()->getSavedGame()->getDifficultyCoefficient();
	_attackAction.actor = _unit;
	_attackAction.run = false;
	_attackAction.weapon = action->weapon;
	_attackAction.number = action->number;
	_escapeAction.number = action->number;
	_knownEnemies = countKnownTargets();
	_visibleEnemies = selectNearestTarget();
	_spottingEnemies = getSpottingUnits(_unit->getPosition());
	_melee = (_unit->getUtilityWeapon(BT_MELEE) != 0);
	_rifle = false;
	_blaster = false;
	// KNOWN_OCCUPANT_PATH_V1 (bench): the enemy's paths, from here to the walk's own (BattlescapeGame::handleAI), do not go
	// through the closest known target the side spotted this turn - findFirePoint aims at it where it stands
	if (AiProbe::knownOccupantPath())
	{
		const BattleUnit *occupant = 0;
		_knownOccAge = -1;
		if (_unit->getFaction() == FACTION_HOSTILE)
		{
			occupant = knownOccupant(_knownOccAge);
		}
		_save->getPathfinding()->setKnownOccupant(_unit, occupant);
	}
	_reachable = _save->getPathfinding()->findReachable(_unit, BattleActionCost());
	// H10 (L2M1, Vitali 09.12 «как игроку»): the enemy's medic first - a comrade on its tile or in front is helped at once and the
	// decision goes on; a turn to a wounded neighbour or a walk onto a comrade's body is handed on
	if (foeFix() && medicHelp(action))
	{
		AiProbe::propose(_unit, 'b', "medic", INT_MIN, *action);
		AiProbe::chosen(_unit, 'b');
		_escapeTUs = 0; _escapeEnergy = 0;
		_ambushTUs = 0;
		_escapePlan.valid = false; // as the bench's revive walk under U3-B: no reserve, no plan
		return;
	}
	const bool revived = AiProbe::revive(_save, _unit, action, _reachable);
	if (revived || AiProbe::flee(_save, _unit, action, _reachable))
	{
		AiProbe::propose(_unit, 'b', revived ? "revive" : "flee", INT_MIN, *action);
		AiProbe::chosen(_unit, 'b');
		// walking onto a downed comrade's body (the stimulant goes on the next think) or away from the enemy it cannot fight
		_escapeTUs = 0; _escapeEnergy = 0;
		_ambushTUs = 0;
		if (foeFix() || AiProbe::staleEscapeFix())
		{
			// step 1 C1 (L2S1): the enemy drops the plan as the bench's U3-B does
			_escapePlan.valid = false; // U3-B: no reserve, no plan (as below, on a walk to another tile)
		}
		return;
	}
	if (!AiProbe::oxceFixes())
	{
		_wasHitBy.clear();
	}
	else if (_wasHitByTurn != _save->getTurn())
	{
		// O14 (BetterAI): who hit the unit is kept to the end of the enemy's turn (TileEngine's reaction, its comment): cleared
		// at the first decision of the unit's turn, not at each - a hit by reaction fire later in this turn is not forgotten
		_wasHitBy.clear();
		_wasHitByTurn = _save->getTurn();
	}
	_foundBaseModuleToDestroy = false;

	if (_unit->getCharging() && _unit->getCharging()->isOut())
	{
		_unit->setCharging(0);
	}
	// The charge target is kept between decisions; a target taken over by the
	// charger's own side since then (or the charger taken over by the target's) is not an enemy any more
	if (_unit->getCharging()
		&& _unit->getCharging()->getFaction() == _unit->getFaction())
	{
		_unit->setCharging(0);
	}

	if (_traceAI)
	{
		if (_unit->getFaction() == FACTION_HOSTILE)
		{
			Log(LOG_INFO) << "Unit has " << _visibleEnemies << "/" << _knownEnemies << " known enemies visible, " << _spottingEnemies << " of whom are spotting him. ";
		}
		else
		{
			Log(LOG_INFO) << "Civilian Unit has " << _visibleEnemies << " enemies visible, " << _spottingEnemies << " of whom are spotting him. ";
		}
		std::string AIMode;
		switch (_AIMode)
		{
		case AI_PATROL:
			AIMode = "Patrol";
			break;
		case AI_AMBUSH:
			AIMode = "Ambush";
			break;
		case AI_COMBAT:
			AIMode = "Combat";
			break;
		case AI_ESCAPE:
			AIMode = "Escape";
			break;
		}
		Log(LOG_INFO) << "Currently using " << AIMode << " behaviour";
	}

	if (_unit->isLeeroyJenkins())
	{
		AiProbe::chosen(_unit, 'l');
		dont_think(action);
		return;
	}

	if (action->weapon)
	{
		const RuleItem *rule = action->weapon->getRules();
		if (_save->canUseWeapon(action->weapon, _unit, false, BA_NONE)) // Note: ammo is not checked here
		{
			if (rule->getBattleType() == BT_FIREARM)
			{
				if (action->weapon->getCurrentWaypoints() != 0)
				{
					_blaster = true;
					reachableWithAttack(BattleActionCost(BA_AIMEDSHOT, _unit, action->weapon));
				}
				else
				{
					_rifle = true;
					reachableWithFirearm(action->weapon);
				}
			}
			else if (rule->getBattleType() == BT_MELEE)
			{
				_melee = true;
				reachableWithAttack(BattleActionCost(BA_HIT, _unit, action->weapon));
			}
		}
		else
		{
			// The attack plan was given this weapon before the check above
			if (_attackAction.weapon == action->weapon)
			{
				_attackAction.weapon = 0;
			}
			action->weapon = 0;
		}
	}

	// The count of visible enemies was taken above with _melee/_rifle left by the
	// previous decision (selectNearestTarget branches on them); it is taken again now that this decision's flags are set
	_visibleEnemies = selectNearestTarget();

	BattleItem *grenadeItem = _unit->getGrenadeFromBelt(_save);
	_grenade = grenadeItem != 0;

	// the tactical rules need cover reachable with the TU left now, not with those of the turn's start
	const bool tactical = AiProbe::tactics(_unit) || AiProbe::careful(_unit);
	// U3-B ESCAPE RESERVE FRESHNESS (clean1: always in the bench): the reserve is the plan's, so it holds only while the
	// plan's contract does - a broken plan leaves no reserve, as upstream has none without a plan, and the line below
	// recomputes it under fire.
	if (_escapeTUs && (foeFix() || AiProbe::staleEscapeFix()) && escapePlanBroken())
	{
		_escapeTUs = 0; _escapeEnergy = 0;
	}
	if (_spottingEnemies && (!_escapeTUs || tactical))
	{
		const ProbeMark mark = probeMark('e');
		setupEscape();
		probeSlot('e', "escape", mark);
	}

	// step 3 A11 (L2S3): an enemy rifleman that also carries a melee weapon plans an ambush - only a unit with no firearm in hand is
	// melee here; the other uses of _melee stay
	const bool meleeOnly = foeFix() ? (_melee && !_rifle) : _melee;
	if (_knownEnemies && !meleeOnly && !_ambushTUs)
	{
		const ProbeMark mark = probeMark('a');
		setupAmbush();
		probeSlot('a', "ambush", mark);
	}

	setupAttack();
	{
		const ProbeMark mark = probeMark('p');
		setupPatrol();
		probeSlot('p', _patrolAction.type == BA_WALK ? "patrol.node" : "patrol.module", mark);
	}

	if (_psiAction.type != BA_NONE && !_didPsi && _save->getTurn() >= _psiAction.weapon->getRules()->getAIUseDelay(_save->getMod()))
	{
		AiProbe::chosen(_unit, 's');
		_didPsi = true;
		action->type = _psiAction.type;
		action->target = _psiAction.target;
		action->number -= 1;
		action->weapon = _psiAction.weapon;
		action->updateTU();
		return;
	}
	else
	{
		_didPsi = false;
	}

	// step 2 A1 (L2S2): a shot (or blow) setupAttack planned at a soldier, paid for now with the turn to the target
	const bool shotReadyNow = shotReady();
	// step 3 B1 (L2S3): the enemy unit's turns in a row in ambush with no contact - it sees no soldier, no soldier it knows of sees it
	if (foeFix())
	{
		if (_AIMode == AI_AMBUSH && !_visibleEnemies && !_spottingEnemies)
		{
			if (_ambushQuietTurn != unitTurn())
			{
				_ambushQuietTurn = unitTurn();
				++_ambushQuiet;
			}
		}
		else
		{
			_ambushQuiet = 0;
			_ambushQuietTurn = -1;
		}
	}
	bool evaluate = false;

	switch (_AIMode)
		{
		case AI_PATROL:
			evaluate = (bool)(_spottingEnemies || _visibleEnemies || _knownEnemies || RNG::percent(10));
			break;
		case AI_AMBUSH:
			evaluate = (!_rifle || !_ambushTUs || _visibleEnemies);
			// step 3 B1 (L2S3): an ambush quiet for more than AMBUSH_QUIET_MAX turns is evaluated again
			if (!evaluate && foeFix() && _ambushQuiet > AMBUSH_QUIET_MAX)
			{
				evaluate = true;
			}
			break;
		case AI_COMBAT:
			evaluate = (_attackAction.type == BA_RETHINK);
			break;
		case AI_ESCAPE:
			evaluate = (!_spottingEnemies || !_knownEnemies);
			// step 2 C5 (L2S2): an escape does not stick while the enemy unit has a shot ready
			if (!evaluate && shotReadyNow)
			{
				evaluate = true;
			}
			break;
			}

	if (_weaponPickedUp)
	{
		evaluate = true;
		_weaponPickedUp = false;
	}
	else if (_spottingEnemies > 2
		|| _unit->getHealth() < 2 * _unit->getBaseStats()->health / 3)
	{
		evaluate = true;
	}


	if (_save->isCheating() && _AIMode != AI_COMBAT)
	{
		evaluate = true;
	}

	if (evaluate)
	{
		evaluateAIMode();
		if (_traceAI)
		{
			std::string AIMode;
			switch (_AIMode)
			{
			case AI_PATROL:
				AIMode = "Patrol";
				break;
			case AI_AMBUSH:
				AIMode = "Ambush";
				break;
			case AI_COMBAT:
				AIMode = "Combat";
				break;
			case AI_ESCAPE:
				AIMode = "Escape";
				break;
			}
			Log(LOG_INFO) << "Re-Evaluated, now using " << AIMode << " behaviour";
		}
	}

	// a shot the evaluator found worth its risk is combat whatever mode the dice gave
	if (_evalChosen)
	{
		_AIMode = AI_COMBAT;
	}

	if (tactical)
	{
		tacticalMode();
	}

	_reserve = BA_NONE;
	// the careful bot kneels by the player's rule (soldiers may), the AI by its own (armor must allow)
	const bool kneelDefault = AiProbe::careful(_unit) && _unit->getType() == "SOLDIER";

	// U3-A STALE ESCAPE PLAN (clean1: always in the bench): the escape plan is reused while its contract holds, computed
	// again here the moment it does not
	if (_AIMode == AI_ESCAPE && (foeFix() || AiProbe::staleEscapeFix()) && escapePlanBroken() != 0)
	{
		const ProbeMark mark = probeMark('e');
		setupEscape();
		probeSlot('e', "escape.stale", mark);
	}

	// step 2 A1 (+B5, C5; L2S2): the dice gave patrol, ambush or an escape that stands while the enemy unit has a shot ready -
	// it takes the shot. An escape that walks away stays (a wounded unit falls back); combat stays as it was. The dice were
	// thrown as before; the plan is the one setupAttack made (a soldier this unit sees now)
	if (_AIMode != AI_COMBAT && _AIMode >= AI_PATROL && _AIMode <= AI_ESCAPE && shotReadyNow && shotReady())
	{
		if (!(_AIMode == AI_ESCAPE && _escapeAction.type == BA_WALK && _escapeAction.target != _unit->getPosition()))
		{
			_AIMode = AI_COMBAT;
		}
	}

	// R2 step 4 (A1 tier 2 + E3): the dice or a failed combat gave patrol while the enemy unit sees a soldier (setupAttack's nearest
	// pick) - it walks toward him: the walk setupAttack planned (a fire point, or the close-range approach), else a step at least 2
	// tiles nearer that no more soldiers see (approachStep). Ambush and escape stay; no random numbers
	if (foeFix() && _AIMode == AI_PATROL && _o4Target && !_o4Target->isOut() && _visibleEnemies)
	{
		if (_attackAction.type == BA_WALK && _attackAction.target != _unit->getPosition())
		{
			_AIMode = AI_COMBAT;
		}
		else if (_attackAction.type == BA_RETHINK && approachStep(_o4Target))
		{
			_AIMode = AI_COMBAT;
		}
	}

	// AI3-IMM (bench): an armor that cannot move has no walking mode - patrol, escape and ambush only plan a walk that
	// UnitWalkBState drops at once; a legal attack from where it stands that setupAttack already made is taken instead
	static const bool immobileNoWalkParam = AiProbe::param("OXCE_AI_IMMOBILE_NO_WALK", 0) != 0;
	const bool immobileNoWalk = foeFix() || immobileNoWalkParam; // step 1 E5 (L2S1): the enemy's by default
	// step 2 C4 (L2S2): an enemy unit that can step nowhere now (findReachable has only its own tile: no time units or energy
	// for a step) is as one that cannot move - no walk is planned for it
	const bool pinned = foeFix() && _unit->getArmor()->allowsMoving() && _reachable.size() <= 1;
	const bool immobile = immobileNoWalk && (!_unit->getArmor()->allowsMoving() || pinned);
	if (immobile && _AIMode != AI_COMBAT)
	{
		const BattleActionType modeType = _AIMode == AI_ESCAPE ? _escapeAction.type : _AIMode == AI_PATROL ? _patrolAction.type
			: _AIMode == AI_AMBUSH ? _ambushAction.type : BA_NONE;
		if (modeType == BA_WALK && _attackAction.type != BA_WALK && _attackAction.type != BA_RETHINK && _attackAction.type != BA_NONE)
		{
			AiProbe::note(_unit, (std::string("immobile.attack ") + "paxe"[_AIMode]).c_str());
			_AIMode = AI_COMBAT;
		}
	}

	switch (_AIMode)
	{
	case AI_ESCAPE:
		_unit->setCharging(0);
		action->type = _escapeAction.type;
		action->target = _escapeAction.target;
		// end this unit's turn.
		action->finalAction = true;
		// ignore new targets.
		action->desperate = true;
		// if armor allow runing then run way from there.
		action->run = _escapeAction.run;
		// spin 180 at the end of your route.
		_unit->setHiding(true);
		break;
	case AI_PATROL:
		_unit->setCharging(0);
		if (action->weapon && action->weapon->getRules()->getBattleType() == BT_FIREARM)
		{
			switch (_unit->getAggression())
			{
			case 0:
				_reserve = BA_AIMEDSHOT;
				break;
			case 1:
				_reserve = BA_AUTOSHOT;
				break;
			case 2:
				_reserve = BA_SNAPSHOT;
				break;
			default:
				break;
			}
		}
		action->type = _patrolAction.type;
		action->target = _patrolAction.target;
		endPatrolIfSpent(action, true);
		break;
	case AI_COMBAT:
		action->type = _attackAction.type;
		action->target = _attackAction.target;
		// this may have changed to a grenade.
		action->weapon = _attackAction.weapon;
		if (action->weapon && action->type == BA_THROW && action->weapon->getRules()->isGrenadeOrProxy())
		{
			// Charged by ProjectileFlyBState when this very throw starts
			AiProbe::primeSet(_unit->getId(), action->weapon);
		}
		// if this is a firepoint action, set our facing.
		action->finalFacing = _attackAction.finalFacing;
		action->updateTU();
		// if this is a "find fire point" action, don't increment the AI counter.
		if (action->type == BA_WALK && _rifle && _unit->getArmor()->allowsMoving()
			// so long as we can take a shot afterwards.
			&& BattleActionCost(BA_SNAPSHOT, _unit, action->weapon).haveTU()
			// step 1 A6 (L2S1): for the enemy once a unit-turn - the next such walk counts as an action
			&& !_o4Step // R2 step 4 E3: the approach step is an action (R-958)
			&& freeFireWalk(action->number))
		{
			action->number -= 1;
		}
		else if (action->type == BA_LAUNCH)
		{
			action->waypoints = _attackAction.waypoints;
		}
		else if (action->type == BA_AIMEDSHOT || action->type == BA_AUTOSHOT)
		{
			action->kneel = _unit->getArmor()->allowsKneeling(kneelDefault);
		}
		if (_evalChosen && action->type != BA_WALK)
		{
			action->kneel = _evalKneel;
		}
		break;
	case AI_AMBUSH:
		_unit->setCharging(0);
		action->type = _ambushAction.type;
		action->target = _ambushAction.target;
		// face where we think our target will appear.
		action->finalFacing = _ambushAction.finalFacing;
		// end this unit's turn.
		action->finalAction = true;
		action->kneel = _unit->getArmor()->allowsKneeling(kneelDefault);
		break;
	default:
		break;
	}
	if (_AIMode >= AI_PATROL && _AIMode <= AI_ESCAPE)
	{
		AiProbe::chosen(_unit, "paxe"[_AIMode]);
	}
	// AI3-IMM (bench): no attack from here - no walk either. The walk it replaces stopped at once and was followed by one more
	// think in the selection (which may roll the sniper's dice): the first drop keeps that think (BA_RETHINK, handleAI runs it
	// at once), a walk chosen again ends the selection, as endPatrolIfSpent does. No time units, no turn, no view change.
	if (immobile && action->type == BA_WALK)
	{
		const char mode = _AIMode >= AI_PATROL && _AIMode <= AI_ESCAPE ? "paxe"[_AIMode] : '?';
		if (_immRetry == 0)
		{
			AiProbe::note(_unit, (std::string("immobile.nowalk.retry ") + mode).c_str());
			_immRetry = 1;
			action->type = BA_RETHINK;
		}
		else
		{
			AiProbe::note(_unit, (std::string("immobile.nowalk.end ") + mode).c_str());
			action->type = BA_NONE;
		}
	}

	// the careful bot on patrol in contact walks half its time units at most and keeps the rest for reaction fire and cover:
	// it ended 77 % of turns with nothing left, 54 % of them in someone's sight (OXCE_AI_HALF)
	if (action->type == BA_WALK && _AIMode == AI_PATROL && AiProbe::halfWalk(_save, _unit))
	{
		BattleActionCost keep;
		keep.Time = _unit->getBaseStats()->tu / 2;
		Position best = _unit->getPosition();
		int bestDist = Position::distanceSq(best, action->target);
		for (int index : _save->getPathfinding()->findReachable(_unit, keep))
		{
			const Position pos = _save->getTileCoords(index);
			const int d = Position::distanceSq(pos, action->target);
			if (d < bestDist)
			{
				bestDist = d;
				best = pos;
			}
		}
		if (best != action->target)
		{
			AiProbe::tally(_unit, best == _unit->getPosition() ? "half.stay" : "half.cut");
			action->target = best;
		}
	}

	if (action->type == BA_WALK)
	{
		// if we're moving, we'll have to re-evaluate our escape/ambush position.
		if (action->target != _unit->getPosition())
		{
			_escapeTUs = 0; _escapeEnergy = 0;
			_ambushTUs = 0;
			// U3-B (clean1: always in the bench): the reserve goes for re-evaluation, so does the plan it was the cost of - a walk
			// that ends without a step (stopped on turning) left the plan valid with no reserve for its path
			if (foeFix() || AiProbe::staleEscapeFix())
			{
				_escapePlan.valid = false;
			}
		}
		else
		{
			AiProbe::note(_unit, "walk.self");
			action->type = BA_NONE;
			// step 3 B3 (L2S3): an enemy ambusher staying on its tile turns to the facing setupAmbush found (where the target coming
			// along its way gives the first line), paid as the player's turn is; handleAI pushes the turn and ends the selection
			if (foeFix() && _AIMode == AI_AMBUSH && action->finalFacing >= 0 && action->finalFacing != _unit->getDirection())
				ambushTurn(action);
		}
	}

	// FIREPOINT_BLOCKED_UNIT_STALL (bench): what the think did instead of the skipped point, and a walk to a blocked point
	// another branch chose (not suppressed in V1, only counted)
	const bool firepointWalk = action->type == BA_WALK && _firepointChosen && action->target == _firepointChosenAt;
	// KNOWN_OCCUPANT_PATH_V2 (bench): the walk to the point findFirePoint or setupAmbush chose keeps that branch's T blocked
	if (firepointWalk && _ko2FpChosenTarget)
	{
		_ko2WalkTarget = _ko2FpChosenTarget;
		_ko2WalkBranch = "fp";
		_ko2WalkTo = action->target;
	}
	else if (action->type == BA_WALK && _AIMode == AI_AMBUSH && _ambushAction.type == BA_WALK && action->target == _ambushAction.target
		&& _ko2AmbChosenTarget)
	{
		_ko2WalkTarget = _ko2AmbChosenTarget;
		_ko2WalkBranch = "amb";
		_ko2WalkTo = action->target;
	}
	if (_fpSuppressedNow)
	{
		const char *after = "fpblocked.after.attack";
		if (action->type == BA_WALK)
			after = firepointWalk ? "fpblocked.after.firepoint" : (_AIMode == AI_PATROL ? "fpblocked.after.patrol" : "fpblocked.after.move");
		else if (action->type == BA_NONE)
			after = "fpblocked.after.end";
		else if (action->type == BA_RETHINK)
			after = "fpblocked.after.rethink";
		else if (action->type == BA_TURN)
			after = "fpblocked.after.turn";
		AiProbe::tally(_unit, after);
	}
	if (_fpBlocked && action->type == BA_WALK && !firepointWalk && action->target == _fpBlockedPoint
		&& _unit->getPosition() == _fpBlockedFrom && _unit->getTimeUnits() == _fpBlockedTu && unitTurn() == _fpBlockedTurn)
	{
		AiProbe::tally(_unit, "fpblocked.other_branch");
	}
}

/**
 * Step 2 A1 (L2S2): the attack setupAttack planned is ready to be taken now: a shot (snap, auto, aimed) or a blow at a soldier
 * of the side it fights (not a civilian; selectNearestTarget took it as seen by this unit now), on a tile, the cost paid now
 * (time units, energy, and so on - haveTU) with the turn to the target (A7), ammo for the mode now. Throws, launches and psi go
 * the old way. Only the enemy side. Reads only what setupAttack left; no line, no random numbers.
 */
bool AIModule::shotReady() const
{
	if (!foeFix() || !_aggroTarget || !_attackAction.weapon || _aggroTarget->getFaction() != _targetFaction)
		return false;
	const BattleActionType t = _attackAction.type;
	if (t != BA_SNAPSHOT && t != BA_AUTOSHOT && t != BA_AIMEDSHOT && t != BA_HIT)
		return false;
	if (!_save->getTile(_attackAction.target))
		return false;
	BattleActionCost c(t, _unit, _attackAction.weapon);
	if (c.Time <= 0 || !c.haveTU() || _unit->getTimeUnits() < c.Time + _unit->getTurnCostTo(_attackAction.target))
		return false;
	return t == BA_HIT || _attackAction.weapon->haveAmmoForActionNow(t);
}

/**
 * Step 2 N2/A3 (L2S2): the range (voxels) within which viewer sees target on a tile of this shade, as TileEngine::visible
 * reads it (getVisibleDistanceMaxHelper, TileEngine.cpp, not reachable from here): dark if the shade is above
 * maxDarknessToSeeUnits; a burning target is seen as by day and without its camouflage; the viewer's dark or day range against
 * the target (camouflage), capped by the global view distance, plus a quarter tile. No line, smoke or psi vision.
 */
int AIModule::sightVoxels(const BattleUnit *viewer, const BattleUnit *target, int shade) const
{
	TileEngine *te = _save->getTileEngine();
	bool dark = shade > te->getMaxDarknessToSeeUnits();
	if (target && target->getFire() > 0)
	{
		target = nullptr;
		dark = false;
	}
	const int tiles = dark ? viewer->getMaxViewDistanceAtDark(target) : viewer->getMaxViewDistanceAtDay(target);
	return std::min(te->getMaxVoxelViewDistance(), tiles * Position::TileXY) + Position::TileXY / 4;
}

/**
 * R2 (the BetterAI row "Honest and stronger enemy"): this unit runs the bodies of this file - the row is on and
 * the unit is hostile. The bot and civilians keep the game's AI.
 */
bool AIModule::foeFix() const
{
	return AiProbe::foeR2() && _unit->getFaction() == FACTION_HOSTILE;
}

/**
 * H10 (L2M1, Vitali 09.12 «как игроку»): the enemy's medic helps a comrade with the targets of the player's medikit (ActionMenuState):
 * a comrade lying unconscious on the medic's tile (allowTargetGround and FriendGround, small, woundable or allowTargetImmune) - its
 * fatal wounds bound part by part, then a stimulant until it wakes; a standing comrade in front (validMeleeRange, allowTargetStanding
 * and FriendStanding, woundable or immune) - its wounds bound part by part (MedikitState). The kit: BT_MEDIKIT past its AI use delay,
 * one use paid as medikit_think pays (use + 4), the heal and the stimulant as the kit's type allows. "Comrade" is the player's
 * "friend" seen from the hostile side: original faction hostile (standing - also playing for it now). Done at once and false: the
 * decision goes on. True, handed on: a turn to the wounded comrade next to the medic with the most wounds (UnitTurnBState charges
 * it; the whole turn and one use paid - a turn short of time units hangs the battle, see carefulGuard), or a walk onto the nearest
 * comrade's body this turn's time units reach with one stimulant to spare. No random numbers.
 */
bool AIModule::medicHelp(BattleAction *action)
{
	_medicTurn = false;
	std::vector<BattleItem*> kits;
	for (auto *item : *_unit->getInventory())
	{
		const RuleItem *rule = item->getRules();
		if (rule->getBattleType() == BT_MEDIKIT && _save->getTurn() >= rule->getAIUseDelay(_save->getMod()))
		{
			kits.push_back(item);
		}
	}
	if (kits.empty())
	{
		return false;
	}
	auto canHeal = [](const BattleItem *k)
	{
		const RuleItem *r = k->getRules();
		return k->getHealQuantity() > 0 && r->getWoundRecovery() > 0 && (r->getMediKitType() == BMT_HEAL || r->getMediKitType() == BMT_NORMAL);
	};
	auto canStim = [](const BattleItem *k)
	{
		const RuleItem *r = k->getRules();
		return k->getStimulantQuantity() > 0 && r->getStunRecovery() > 0 && (r->getMediKitType() == BMT_STIMULANT || r->getMediKitType() == BMT_NORMAL);
	};
	auto useTU = [&](BattleItem *k)
	{
		BattleActionCost c(BA_USE, _unit, k);
		return c.Time + 4;
	};
	// one use, paid as medikit_think pays; false - not paid. A consumable kit used up leaves the list (nullptr).
	auto use = [&](BattleItem *&k, BattleUnit *target, BattleMediKitAction what, UnitBodyPart part)
	{
		BattleAction a;
		a.weapon = k;
		a.type = BA_USE;
		a.actor = _unit;
		a.updateTU();
		a.Time += 4; // the AI's hardcoded 4 TUs for taking the kit
		if (!a.spendTU())
		{
			return false;
		}
		_save->getTileEngine()->medikitUse(&a, target, what, part);
		const bool gone = k->getRules()->isConsumable() && k->getPainKillerQuantity() == 0 && k->getStimulantQuantity() == 0
			&& k->getHealQuantity() == 0;
		_save->getTileEngine()->medikitRemoveIfEmpty(&a);
		if (gone)
		{
			k = nullptr;
		}
		return true;
	};
	auto lying = [&](BattleUnit *bu)
	{
		Tile *tile = _save->getTile(bu->getPosition());
		if (!tile)
		{
			return false;
		}
		for (const auto *bi : *tile->getInventory())
		{
			if (bi->getUnit() == bu)
			{
				return true;
			}
		}
		return false;
	};
	auto downed = [&](BattleUnit *bu, const BattleItem *k)
	{
		const RuleItem *r = k->getRules();
		return bu != _unit && bu->getStatus() == STATUS_UNCONSCIOUS && bu->getOriginalFaction() == FACTION_HOSTILE && !bu->isBigUnit()
			&& bu->getHealth() > 0 && (bu->isWoundable() || r->getAllowTargetImmune()) && r->getAllowTargetGround()
			&& r->getAllowTargetFriendGround() && lying(bu);
	};
	auto standing = [&](BattleUnit *bu, const BattleItem *k)
	{
		const RuleItem *r = k->getRules();
		return bu && bu != _unit && !bu->isOut() && bu->getOriginalFaction() == FACTION_HOSTILE && bu->getFaction() == FACTION_HOSTILE
			&& (bu->isWoundable() || r->getAllowTargetImmune()) && r->getAllowTargetStanding() && r->getAllowTargetFriendStanding();
	};
	auto firstWound = [](BattleUnit *bu)
	{
		for (int i = 0; i < BODYPART_MAX; ++i)
		{
			if (bu->getFatalWound((UnitBodyPart)i) > 0)
			{
				return (UnitBodyPart)i;
			}
		}
		return BODYPART_MAX;
	};
	// bind the comrade's wounds with every kit that may; returns the wounds bound
	auto bind = [&](BattleUnit *bu, bool onGround)
	{
		int bound = 0;
		for (auto *&k : kits)
		{
			while (k && canHeal(k) && (onGround ? downed(bu, k) : standing(bu, k)) && firstWound(bu) != BODYPART_MAX)
			{
				const int before = bu->getFatalWounds();
				if (!use(k, bu, BMA_HEAL, firstWound(bu)))
				{
					return bound;
				}
				bound += std::max(0, before - bu->getFatalWounds());
			}
		}
		return bound;
	};
	// 1. a comrade's body on the medic's own tile
	bool bodyHere = false;
	for (auto *bu : *_save->getUnits())
	{
		if (bu->getPosition() != _unit->getPosition() || bu == _unit || bu->getStatus() != STATUS_UNCONSCIOUS)
		{
			continue;
		}
		bool any = false;
		for (auto *k : kits)
		{
			any = any || (k && downed(bu, k) && (canHeal(k) || canStim(k)));
		}
		if (!any)
		{
			continue;
		}
		bodyHere = true;
		bind(bu, true);
		bool shortTU = false;
		for (auto *&k : kits)
		{
			while (!shortTU && k && canStim(k) && downed(bu, k))
			{
				if (!use(k, bu, BMA_STIMULANT, BODYPART_TORSO))
				{
					shortTU = true;
					break;
				}
			}
		}
	}
	// 2. a wounded comrade standing in front
	Position dest;
	if (_save->getTileEngine()->validMeleeRange(_unit->getPosition(), _unit->getDirection(), _unit, 0, &dest, false))
	{
		Tile *tile = _save->getTile(dest);
		BattleUnit *bu = tile ? tile->getUnit() : 0;
		bool any = false;
		for (auto *k : kits)
		{
			any = any || (k && canHeal(k) && standing(bu, k));
		}
		if (any && bu->getFatalWounds() > 0)
		{
			bind(bu, false);
		}
	}
	// 3. a wounded comrade next to the medic, not in front: turn to it (handed on)
	{
		BattleUnit *best = 0;
		int bestDir = -1;
		BattleItem *kit = 0;
		for (int dir = 0; dir < 8; ++dir)
		{
			if (dir == _unit->getDirection()
				|| !_save->getTileEngine()->validMeleeRange(_unit->getPosition(), dir, _unit, 0, &dest, false))
			{
				continue;
			}
			Tile *tile = _save->getTile(dest);
			BattleUnit *bu = tile ? tile->getUnit() : 0;
			if (!bu || bu->getFatalWounds() <= 0 || (best && (bu->getFatalWounds() < best->getFatalWounds()
				|| (bu->getFatalWounds() == best->getFatalWounds() && bu->getId() >= best->getId()))))
			{
				continue;
			}
			for (auto *k : kits)
			{
				if (k && canHeal(k) && standing(bu, k))
				{
					best = bu;
					bestDir = dir;
					kit = k;
					break;
				}
			}
		}
		if (best)
		{
			Position v;
			Pathfinding::directionToVector(bestDir, &v);
			const Position to = _unit->getPosition() + v;
			const int turn = _unit->getTurnCostTo(to);
			if (turn > 0 && _unit->getTimeUnits() >= turn + useTU(kit))
			{
				action->type = BA_TURN;
				action->target = to;
				action->kneel = false;
				_medicTurn = true;
				return true;
			}
		}
	}
	// 4. no body here: walk onto the nearest comrade's body this turn reaches with one stimulant to spare
	if (bodyHere)
	{
		return false;
	}
	Position target;
	int bestTU = -1;
	for (auto *bu : *_save->getUnits())
	{
		if (bu == _unit || bu->getStatus() != STATUS_UNCONSCIOUS || bu->getPosition() == _unit->getPosition()
			|| std::find(_reachable.begin(), _reachable.end(), _save->getTileIndex(bu->getPosition())) == _reachable.end())
		{
			continue;
		}
		int cost = -1;
		for (auto *k : kits)
		{
			if (k && canStim(k) && downed(bu, k) && (cost < 0 || useTU(k) < cost))
			{
				cost = useTU(k);
			}
		}
		if (cost < 0)
		{
			continue;
		}
		const int walk = _save->getPathfinding()->reachedTU(bu->getPosition());
		if (walk < 0 || walk + cost > _unit->getTimeUnits() || (bestTU >= 0 && walk >= bestTU))
		{
			continue;
		}
		bestTU = walk;
		target = bu->getPosition();
	}
	if (bestTU < 0)
	{
		return false;
	}
	action->type = BA_WALK;
	action->target = target;
	action->run = false;
	return true;
}

/**
 * Step 1 A6 (L2S1): may this "find fire point" walk be free (action->number not counted)? Always for the bot and civilians; for
 * the enemy once a unit-turn - the next one counts as an action, as any walk does.
 */
bool AIModule::freeFireWalk(int number)
{
	if (!foeFix())
	{
		return true;
	}
	if (_freeWalkTurn != unitTurn())
	{
		_freeWalkTurn = unitTurn();
		_freeWalks = 0;
	}
	if (_freeWalks >= 1)
	{
		return false;
	}
	++_freeWalks;
	return true;
}

namespace
{
/// Step 1 E4: a Pathfinding of the AI's own for the neighbour steps (as AiProbe's probePathfinding) - the battle's one holds the
/// path the walk is about to take.
Pathfinding *stepPathfinding(SavedBattleGame *save)
{
	static std::unique_ptr<Pathfinding> own;
	static const SavedBattleGame *ownSave = nullptr;
	static Position ownSize;
	const Position mapSize(save->getMapSizeX(), save->getMapSizeY(), save->getMapSizeZ());
	if (!own || ownSave != save || ownSize != mapSize) // a new battle may get the old one's address
	{
		own.reset(new Pathfinding(save));
		ownSave = save;
		ownSize = mapSize;
	}
	return own.get();
}
}

/**
 * Step 1 E4 (L2S1): ENERGY_PATROL_END_V2 of the bench (AiProbe::patrolOutOfEnergy, firstStep, staticStep) for the enemy. The
 * first step of the path the battle's Pathfinding holds is checked as UnitWalkBState checks it, in its order (kneeling, an invalid
 * step, time units, energy); only a step stopped by energy is asked about. Then the cheapest step to a neighbouring tile by energy,
 * other units aside: the step cost in all 10 directions with the walk's move type, the other units lifted off the tiles around for
 * the count and put straight back (they are a passing obstacle; the terrain, the stairs and the unit's size are not). The patrol is
 * spent when such a step exists and costs more energy than is left. No random numbers.
 */
bool AIModule::patrolNoEnergyStep(const BattleAction &action, bool pushed) const
{
	if (!foeFix() || !pushed)
	{
		return false;
	}
	Pathfinding *pf = _save->getPathfinding();
	const std::vector<int> &path = pf->getPath();
	if (path.empty())
	{
		return false;
	}
	const BattleActionMove bam = action.getMoveType();
	const PathfindingStep first = pf->getTUCost(_unit->getPosition(), path.back(), _unit, nullptr, bam); // paths are stored reversed
	const int tu = _unit->getTimeUnits(), energy = _unit->getEnergy();
	const bool kneel = _unit->isKneeled();
	const int stand = kneel ? _unit->getKneelUpCost() : 0;
	if (kneel && !(_unit->getArmor()->allowsKneeling(_unit->getType() == "SOLDIER") && !_unit->isFloating()
		&& _save->getBattleGame()->checkReservedTU(_unit, stand, 0, true)))
	{
		return false; // stopped by kneeling
	}
	if (first.cost.time == Pathfinding::INVALID_MOVE_COST || first.cost.time > tu - stand || first.cost.energy <= energy)
	{
		return false; // an invalid step, not enough time units, or the energy is there
	}
	Pathfinding *own = stepPathfinding(_save);
	const Position from = _unit->getPosition();
	int snEn = -1, snN = 0;
	{
		struct LiftUnits
		{
			std::vector<std::pair<Tile*, BattleUnit*>> lifted;
			~LiftUnits() { for (const auto &l : lifted) l.first->setUnit(l.second); }
		} lift;
		const int big = _unit->getArmor()->getSize() - 1; // the box covers the footprint of a large unit and its neighbours
		for (int z = from.z - 2; z <= from.z + 1; ++z)
			for (int x = from.x - 1; x <= from.x + big + 1; ++x)
				for (int y = from.y - 1; y <= from.y + big + 1; ++y)
				{
					Tile *t = _save->getTile(Position(x, y, z));
					if (t && t->getUnit() && t->getUnit() != _unit)
					{
						lift.lifted.push_back({ t, t->getUnit() });
						t->setUnit(nullptr);
					}
				}
		for (int dir = 0; dir <= Pathfinding::DIR_DOWN; ++dir)
		{
			const PathfindingStep r = own->getTUCost(from, dir, _unit, nullptr, bam);
			if (r.cost.time >= Pathfinding::INVALID_MOVE_COST || r.pos == from) continue;
			++snN;
			if (snEn < 0 || r.cost.energy < snEn) snEn = r.cost.energy;
		}
	}
	const bool spent = snN > 0 && energy < snEn;
	return spent;
}

/**
 * L2 (064 / AF-116 / A-020): the tiles a firearm without waypoints can be walked to and still fire from in at least one of
 * its modes. Each of snap, auto and aimed counts if the weapon has it (a cost in TU), its own slot holds the ammo for it,
 * the weapon may be used in it (canUseWeapon) and the unit can pay its whole cost now; of those, a mode no cheaper than
 * another in both TU and energy adds nothing. A tile is in the list if the walk to it leaves the whole cost of one such
 * mode - the union of findReachable over them, no mixed cost of two modes. No such mode: the snap reserve, as before.
 * One mode left (the usual snap): the same list and budgets as before.
 * @param weapon The firearm.
 */
void AIModule::reachableWithFirearm(BattleItem *weapon)
{
	std::vector<BattleActionCost> modes;
	for (BattleActionType bt : { BA_SNAPSHOT, BA_AUTOSHOT, BA_AIMEDSHOT })
	{
		BattleActionCost c(bt, _unit, weapon);
		if (c.Time > 0 && weapon->haveAmmoForActionNow(bt) && _save->canUseWeapon(weapon, _unit, false, bt) && c.haveTU())
			modes.push_back(c);
	}
	std::vector<BattleActionCost> kept;
	for (size_t i = 0; i < modes.size(); ++i)
	{
		bool dominated = false;
		for (size_t j = 0; j < modes.size() && !dominated; ++j)
		{
			if (i == j)
				continue;
			const bool noWorse = modes[j].Time <= modes[i].Time && modes[j].Energy <= modes[i].Energy;
			const bool better = modes[j].Time < modes[i].Time || modes[j].Energy < modes[i].Energy;
			// of two equal costs the first one stays
			dominated = noWorse && (better || j < i);
		}
		if (!dominated)
			kept.push_back(modes[i]);
	}
	if (kept.size() <= 1)
	{
		reachableWithAttack(kept.empty() ? BattleActionCost(BA_SNAPSHOT, _unit, weapon) : kept.front());
		return;
	}
	// several modes, each better in TU or in energy: the first one's list in its order, then the tiles the others add
	const bool reachCost = (bestCellBits() & AiProbe::BC_REACHCOST) != 0;
	std::vector<int> cost;
	if (reachCost)
		cost.assign(_save->getMapSizeXYZ(), -1);
	std::vector<char> in(_save->getMapSizeXYZ(), 0);
	_reachableWithAttack.clear();
	// bench only (FIREPOINT_ENERGY_PATH_V1, AiProbe::firepointPathOver, a stub in the release): what is left for the walk
	// is the most any one of the modes leaves, in TU and in energy - an upper bound, not the budget of one mode
	_reachableTuMax = INT_MIN;
	_reachableEnergyMax = INT_MIN;
	for (const BattleActionCost &c : kept)
	{
		const std::vector<int> one = _save->getPathfinding()->findReachable(_unit, c);
		_reachableTuMax = std::max(_reachableTuMax, _unit->getTimeUnits() - c.Time);
		_reachableEnergyMax = std::max(_reachableEnergyMax, _unit->getEnergy() - c.Energy);
		for (int index : one)
		{
			if (reachCost)
			{
				const int tu = _save->getPathfinding()->reachedTU(_save->getTileCoords(index));
				if (cost[index] < 0 || tu < cost[index])
					cost[index] = tu;
			}
			if (!in[index])
			{
				in[index] = 1;
				_reachableWithAttack.push_back(index);
			}
		}
	}
	if (reachCost)
		_reachCost = cost;
}

/**
 * Step 3 (L2S3, follow-up of step 2 B6): the patrol's walk is refused on its first step by the patrol's reserve (checkReservedTU, as
 * UnitWalkBState asks it before the step) - the patrol is spent for this unit-turn, as step 1 E4 does for energy. Only a valid first
 * step the unit has time units and energy for (other refusals are not this one); a kneeling unit is left as it is. No random numbers.
 */
bool AIModule::patrolReserveStep(const BattleAction &action, bool pushed) const
{
	if (!foeFix() || !pushed || _unit->isKneeled())
	{
		return false;
	}
	Pathfinding *pf = _save->getPathfinding();
	const std::vector<int> &path = pf->getPath();
	if (path.empty())
	{
		return false;
	}
	const PathfindingStep first = pf->getTUCost(_unit->getPosition(), path.back(), _unit, nullptr, action.getMoveType()); // reversed
	if (first.cost.time == Pathfinding::INVALID_MOVE_COST || first.cost.time > _unit->getTimeUnits() || first.cost.energy > _unit->getEnergy())
	{
		return false;
	}
	if (_save->getBattleGame()->checkReservedTU(_unit, first.cost.time, first.cost.energy, true))
	{
		return false;
	}
	return true;
}

/**
 * R2 O1 (stand L2O1): the walk handleAI_r2 is about to push (not to an item) stops at its first step, as UnitWalkBState tests it in
 * its order: time units, energy, the reserve (a kneeling unit and an invalid step are not this rule's). It is remembered with its
 * unit-turn, place, target, time units and energy; nothing else changes - the walk is pushed and refused as before.
 */
void AIModule::noteWalkRefused(const BattleAction &action, bool pushed)
{
	if (!foeFix() || !pushed || _unit->isKneeled())
	{
		return;
	}
	Pathfinding *pf = _save->getPathfinding();
	const std::vector<int> &path = pf->getPath();
	if (path.empty())
	{
		return;
	}
	const PathfindingStep first = pf->getTUCost(_unit->getPosition(), path.back(), _unit, nullptr, action.getMoveType()); // reversed
	const int tu = _unit->getTimeUnits(), energy = _unit->getEnergy();
	if (first.cost.time == Pathfinding::INVALID_MOVE_COST)
	{
		return;
	}
	if (first.cost.time <= tu && first.cost.energy <= energy
		&& _save->getBattleGame()->checkReservedTU(_unit, first.cost.time, first.cost.energy, true))
	{
		return;
	}
	_walkRefusedTurn = unitTurn();
	_walkRefusedAt = _unit->getPosition();
	_walkRefusedTarget = action.target;
	_walkRefusedTu = tu;
	_walkRefusedEnergy = energy;
}

/**
 * R2 O1 (stand L2O1): is the walk this think chose the one remembered as refused at its first step this unit-turn - the same target
 * from the same place with the same time units and energy? Then it would be refused the same way.
 */
bool AIModule::walkRefusedBefore(const BattleAction &action) const
{
	return foeFix() && action.type == BA_WALK && _walkRefusedTurn == unitTurn() && _walkRefusedAt == _unit->getPosition()
		&& _walkRefusedTarget == action.target && _walkRefusedTu == _unit->getTimeUnits() && _walkRefusedEnergy == _unit->getEnergy();
}

/*
 * Sets up a patrol action.
 * this is mainly going from node to node, moving about the map.
 * handles node selection, and fills out the _patrolAction with useful data.
 */
void AIModule::setupPatrol_r2()
{
	_patrolAction.clearTU();
	_prClass.clear();
	if (_toNode != 0 && _unit->getPosition() == _toNode->getPosition())
	{
		if (_traceAI)
		{
			Log(LOG_INFO) << "Patrol destination reached!";
		}
		// destination reached
		// head off to next patrol node
		_prevNode = _fromNode; // step 1 E1 (L2S1): the node it came from
		_fromNode = _toNode;
		freePatrolTarget();
		_toNode = 0;
		// take a peek through window before walking to the next node
		int dir = _save->getTileEngine()->faceWindow(_unit->getPosition());
		if (dir != -1 && dir != _unit->getDirection())
		{
			_unit->lookAt(dir);
			while (_unit->getStatus() == STATUS_TURNING)
			{
				_unit->turn();
			}
			// The unit now faces another way - its view is brought in line with its facing
			// (as UnitTurnBState does). The turn stays free and reaction fire is not asked: both are rules, not defects.
			_save->getTileEngine()->calculateFOV(_unit);
		}
	}

	if (_fromNode == 0)
	{
		// assume closest node as "from node"
		// on same level to avoid strange things, and the node has to match unit size or it will freeze
		int closest = 1000000;
		for (auto* node : *_save->getNodes())
		{
			if (node->isDummy())
			{
				continue;
			}
			int d = Position::distanceSq(_unit->getPosition(), node->getPosition());
			if (_unit->getPosition().z == node->getPosition().z
				&& d < closest
				&& (!(node->getType() & Node::TYPE_SMALL) || _unit->getArmor()->getSize() == 1))
			{
				_fromNode = node;
				closest = d;
			}
		}
	}
	int triesLeft = 5;
	// PATROL_REUSE_PROBE (bench, passive): the node stored in an earlier think is kept without a new search
	const bool keptNode = _toNode != 0;
	if (keptNode && AiProbe::patrolReuseProbe())
	{
		patrolReuseProbe();
	}
	// STALE_PATROL_NODE_V1 (bench): the kept node passes the check a new one does below - no path by this unit's own search
	// (which sees only what the unit may know) and it is dropped for a new choice; why there is none is not asked
	const bool staleCheck = keptNode && (foeFix() || AiProbe::stalePatrolNode()); // step 1 E2 (L2S1): the enemy's always
	Position staleOld(-1, -1, -1);
	if (staleCheck)
	{
		Pathfinding *pf = _save->getPathfinding();
		// EXACT_STALE_REACH_V1 (bench): the same question answered by Pathfinding::witnessReach where it proves the answer - a
		// path found under the cap, or every reachable tile taken with nothing the cap dropped left unreached; the rest goes
		// to the full search; so does a check with KNOWN_OCCUPANT_PATH_V1's target set, whose hits only calculate counts
		const int exact = foeFix() ? 1 : AiProbe::staleExact(); // step 1 E2 (L2S1): the enemy's by witnessReach
		int ans = 2, wexp = 0;
		if (exact && !pf->getKnownOccupant(_unit))
		{
			int wcost = -1;
			const int w = pf->witnessReach(_unit, _toNode->getPosition(), 4, wexp, wcost);
			ans = w == 1 ? 1 : (w == 0 || w == -1) ? 0 : 2; // -1: calculate refuses before searching, no path either
			if (exact == 3 && ans == 1 && wcost > 300)
			{
				ans = 0; // the broken control: a search's own limit taken for no path
			}
		}
		bool noPath = ans == 0;
		int full = -1;
		if (ans == 2 || exact == 2)
		{
			// STALE_REACH_SHADOW (bench, passive): the check's own time, then the same question by other searches
			const bool shadow = AiProbe::staleShadow();
			const auto t0 = shadow ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
			pf->calculate(_unit, _toNode->getPosition(), BAM_NORMAL);
			const bool fullNoPath = pf->getStartDirection() == -1;
			if (shadow)
			{
				const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
				AiProbe::staleShadowAsk(_save, _unit, _toNode->getPosition(), fullNoPath, pf->getExpanded(), pf->getTotalTUCost(), ns);
			}
			pf->abortPath();
			full = fullNoPath ? 0 : 1;
			if (ans == 2)
			{
				noPath = fullNoPath;
			}
		}
		else
		{
			pf->settleWitness(_unit);
		}
		if (exact)
		{
			AiProbe::staleExactAsked(_unit, _toNode->getPosition(), ans, wexp, full);
		}
		if (noPath)
		{
			staleOld = _toNode->getPosition();
			freePatrolTarget();
			_toNode = 0;
		}
	}
	// the kept node passes again the safety test getPatrolNode gave it when it was chosen: a fire lit there since, a
	// grenade's blast (aliens), a comrade shot there (TYPE_DANGEROUS) - it is freed and a new one is chosen below
	bool unsafeCleared = false;
	if (_toNode != 0 && (!_save->isPatrolPlaceSafe(_unit, _toNode->getPosition()) || (_toNode->getType() & Node::TYPE_DANGEROUS)))
	{
		freePatrolTarget();
		unsafeCleared = true;
	}
	const int staleAge = _toNodeTurn < 0 ? -1 : _save->getTurn() - _toNodeTurn;
	// O8 (BetterAI): a node with no path is held as allocated for the rest of the tries - else the guard's choice (the
	// highest flags, no chance in it) picks it again and all five tries go to the same node; freed after the loop
	std::vector<Node*> noPathNodes;
	const bool oxceFixes = true; // Defects of the common rules, not under BetterAI

	while (_toNode == 0 && triesLeft)
	{
		triesLeft--;
		// look for a new node to walk towards
		bool scout = true;
		if (_save->getMissionType() != "STR_BASE_DEFENSE")
		{
			// after turn 20 or if the morale is low, everyone moves out the UFO and scout
			// also anyone standing in fire should also probably move
			if (_save->isCheating() || !_fromNode || _fromNode->getRank() == 0 ||
				(_save->getTile(_unit->getPosition()) && _save->getTile(_unit->getPosition())->getFire()))
			{
				scout = true;
			}
			else
			{
				scout = false;
			}
		}

		// in base defense missions, the smaller aliens walk towards target nodes - or if there, shoot objects around them
		else if (_unit->getArmor()->getSize() == 1 && _unit->getOriginalFaction() == FACTION_HOSTILE &&
				_attackAction.weapon &&
				_attackAction.weapon->getRules()->getAccuracySnap() &&
				!_attackAction.weapon->getRules()->getArcingShot() &&
				_attackAction.weapon->getAmmoForAction(BA_SNAPSHOT) &&
				!_attackAction.weapon->getAmmoForAction(BA_SNAPSHOT)->getRules()->getArcingShot() &&
				_attackAction.weapon->getAmmoForAction(BA_SNAPSHOT)->getRules()->getDamageType()->isDirect() &&
				_attackAction.weapon->getAmmoForAction(BA_SNAPSHOT)->getRules()->getDamageType()->ToTile > 0.01f)
		{
			// can i shoot an object?
			// no node on the unit's level: not read (AUD05-015) - for every AI, the game stopped here
			// the room counted and the room scanned below are one: the unit stands in the room of its target node (after
			// a fight it may stand elsewhere, and then it walks to a target node as one that is not at one)
			if (_fromNode && _fromNode->isTarget() &&
				_unit->getPosition().x / 10 == _fromNode->getPosition().x / 10 &&
				_unit->getPosition().y / 10 == _fromNode->getPosition().y / 10 &&
				_save->canUseWeapon(_attackAction.weapon, _unit, false, BA_SNAPSHOT) &&
				_save->getModuleMap()[_fromNode->getPosition().x / 10][_fromNode->getPosition().y / 10].second > 0)
			{
				// scan this room for objects to destroy
				int x = (_unit->getPosition().x/10)*10;
				int y = (_unit->getPosition().y/10)*10;
				// O12 (BetterAI): the whole 10x10 module, not its first 9x9, and no tile off the map
				const int span = oxceFixes ? 10 : 9;
				for (int i = x; i < x+span; i++)
				for (int j = y; j < y+span; j++)
				{
					if (oxceFixes && !_save->getTile(Position(i, j, 1)))
					{
						continue;
					}
					MapData *md = _save->getTile(Position(i, j, 1))->getMapData(O_OBJECT);
					if (md && md->isBaseModule())
					{
						_patrolAction.actor = _unit;
						_patrolAction.target = Position(i, j, 1);
						_patrolAction.weapon = _attackAction.weapon;
						_patrolAction.type = BA_SNAPSHOT;
						_patrolAction.updateTU();
						_foundBaseModuleToDestroy = _save->getMod()->getAIDestroyBaseFacilities();
						return;
					}
				}
			}
			else
			{
				// find closest high value target which is not already allocated
				int closest = 1000000;
				BattleUnit* nodeunit = nullptr;
				for (auto* node : *_save->getNodes())
				{
					if (node->isDummy())
					{
						continue;
					}

					nodeunit = _save->getTile(node->getPosition())->getUnit();
					if (nodeunit && nodeunit->getFaction() == _unit->getFaction())
					{
						continue;
					}

					if (node->isTarget() && !node->isAllocated() && _save->getModuleMap()[node->getPosition().x / 10][node->getPosition().y / 10].second > 0)
					{
						int d = Position::distanceSq(_unit->getPosition(), node->getPosition());
						// The node the unit stands on is not a destination, the first one included
						if (node == _fromNode)
						{
							continue;
						}
						if (!_toNode ||  (d < closest && node != _fromNode))
						{
							_toNode = node;
							closest = d;
						}
					}
				}
			}
		}

		if (_toNode == 0)
		{
			// step 1 E1 (L2S1): an enemy guard does not go back to the node it came from while another is there (no shuttle
			// between two nodes); with none other - as before. A guard's choice has no dice (its from node is known).
			Node *avoid = (foeFix() && !scout && _prevNode && _prevNode != _fromNode) ? _prevNode : nullptr;
			_toNode = _save->getPatrolNode(scout, _unit, _fromNode, avoid);
			if (_toNode == 0 && avoid)
			{
				_toNode = _save->getPatrolNode(scout, _unit, _fromNode);
			}
			else if (_toNode != 0 && avoid && false && _save->getPatrolNode(scout, _unit, _fromNode) == avoid)
			{
			}
			if (_toNode == 0)
			{
				_toNode = _save->getPatrolNode(!scout, _unit, _fromNode);
			}
		}

		if (_toNode != 0)
		{
			_save->getPathfinding()->calculate(_unit, _toNode->getPosition(), BAM_NORMAL);
			if (_save->getPathfinding()->getStartDirection() == -1)
			{
				if (oxceFixes && !_toNode->isAllocated())
				{
					_toNode->allocateNode();
					noPathNodes.push_back(_toNode);
				}
				_toNode = 0;
			}
			_save->getPathfinding()->abortPath();
		}
	}
	for (auto* node : noPathNodes)
	{
		node->freeNode();
	}

	const bool staleCleared = staleOld.x != -1;
	if (_toNode != 0 && (!keptNode || staleCleared || unsafeCleared))
	{
		_toNodeTurn = _save->getTurn();
	}
	if (staleCheck)
	{
		AiProbe::stalePatrolChecked(_unit, staleCleared, staleOld, staleAge, _toNode ? _toNode->getPosition() : Position(-1, -1, -1));
	}
	if (_toNode != 0)
	{
		_toNode->allocateNode();
		_patrolAction.actor = _unit;
		_patrolAction.type = BA_WALK;
		_patrolAction.target = _toNode->getPosition();
	}
	else
	{
		_patrolAction.type = BA_RETHINK;
	}
}

/**
 * Try to set up an ambush action
 * The idea is to check within a 11x11 tile square for a tile which is not seen by our aggroTarget,
 * but that can be reached by him. we then intuit where we will see the target first from our covered
 * position, and set that as our final facing.
 * Fills out the _ambushAction with useful data.
 */
void AIModule::setupAmbush_r2()
{
	_ambushAction.type = BA_RETHINK;
	// The facing of a previous ambush does not outlive it
	_ambushAction.finalFacing = -1;
	int bestScore = 0;
	_ambushTUs = 0;
	std::vector<int> path;
	bool fastPass = false;
	_ko2AmbChosenTarget = 0;

	if (selectClosestKnownEnemy())
	{
		// AI2-H FAIR KNOWLEDGE: the whole ambush estimation (the enemy's eyes, its paths to the nodes, the facing walk) runs with
		// the target where this side knows it to be; no change unless that is not its current place
		Position knownPos;
		int knownDir = 0;
		const int knownKind = knownPlace(_aggroTarget, "ambush", knownPos, knownDir);
		AiKnownPlace known(_save, _aggroTarget, knownKind, knownPos, knownDir);
		// KNOWN_OCCUPANT_PATH_V2 (bench): the target it hides from blocks its own tile for this unit's searches to the nodes;
		// the target's own searches (can it reach the node) are not touched
		bool ko2Old = false;
		const BattleUnit *ko2 = knownOccupantV2(ko2Old);
		if (AiProbe::knownOccupantPathV2() && _unit->getFaction() == FACTION_HOSTILE)
		{
			_ko2AmbRan = true;
			_ko2AmbTarget = ko2;
			_ko2AmbOld = ko2Old;
		}
		const int BASE_SYSTEMATIC_SUCCESS = 100;
		const int COVER_BONUS = 25;
		const int FAST_PASS_THRESHOLD = 80;
		Position origin = _save->getTileEngine()->getSightOriginVoxel(_aggroTarget);
		AiProbe::ambushBegin(_save, _unit, _aggroTarget);
		AiProbe::hypoBegin(_unit, "ambush", _spottingEnemies);
		// AMBUSH_NEGATIVE_MEMO_V2 (bench, AiProbe::ambushMemo): the tiles the enemy's first search of this call that ran out of
		// open nodes closed - everything it can reach from where it stands (Pathfinding::closedTiles); a node whose search would
		// end outside them (Pathfinding::finalPositionFor) has no path from it, and that search is skipped. Empty until such a search; dies with this call, nothing crosses decisions.
		// Invariant (accepted 01.10): only NO_PATH proven by a full A* - open list emptied, no early refusal, no cap hit
		// (closedTiles is empty otherwise) - is remembered; a positive answer is never reused; the memo lives in this call only.
		// Widening any of the three (another search's result, a cap, a longer life) is a new change with its own acceptance:
		// seven streams = against the memo off, mode 2 (verify) with 0 disagreements, fair22 IDENTICAL.
		const int memo = AiProbe::ambushMemo();
		std::vector<char> enemyReach;
		// CELL_PROF (bench, passive): as in findFirePoint; the index counts the nodes that pass the cheap checks
		const bool cellProf = AiProbe::cellProf();
		std::vector<std::pair<int, int>> cellReal;
		int cellIdx = -1, cellBreak = -1;
		const auto cellT0 = cellProf ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
		// BEST_CELL (bench): LEVELS - the nodes one level below and above too; AMB_BEST - every node of the window, an equal
		// score taken by chance (reservoir over the ties); REACHCOST - a node that cannot beat the best skips both searches
		const int cellBits = bestCellBits();
		const bool ambLevels = (cellBits & AiProbe::BC_LEVELS) != 0;
		const bool ambBest = (cellBits & AiProbe::BC_AMB_BEST) != 0;
		int ambTies = 0;
		// step 3 B2 (L2S3): the enemy keeps the best AMBUSH_CANDS nodes (score, then the distance to where its side knows the target to
		// be, then the map's order) and takes the first from which the target's way here gives a line; none - no ambush. No random
		// numbers; the bench's AMB_BEST draw is not used with it
		const bool b2 = foeFix() && !ambBest;
		// R2 speed (I6): the enemy remembers NO_PATH as the bench memo does, by the exact rule (Pathfinding::componentTiles), always
		// when the bench memo is off; a skipped search leaves the state of a failed one (settleWitness). Decisions as without it.
		const bool o5 = b2 && memo == 0;
		struct AmbCand { int score; int dist; int order; Position pos; int tus; std::vector<int> path; };
		std::vector<AmbCand> cands;

		// we'll use node positions for this, as it gives map makers a good degree of control over how the units will use the environment.
		for (const auto* node : *_save->getNodes())
		{
			if (node->isDummy())
			{
				continue;
			}
			AiProbe::ambushNode(0);
			Position pos = node->getPosition();
			Tile *tile = _save->getTile(pos);
			if (tile == 0 || Position::distance2d(pos, _unit->getPosition()) > 10
				|| (ambLevels ? std::abs(pos.z - _unit->getPosition().z) > 1 : pos.z != _unit->getPosition().z) || tile->getDangerous() ||
				std::find(_reachableWithAttack.begin(), _reachableWithAttack.end(), _save->getTileIndex(pos))  == _reachableWithAttack.end())
				continue; // just ignore unreachable tiles
			AiProbe::ambushNode(1);
			++cellIdx;

			if (_traceAI)
			{
				// colour all the nodes in range purple.
				tile->setPreview(10);
				tile->setMarkerColor(13);
			}

			// make sure we can't be seen here.
			Position target;
			if (AiProbe::hypoLos())
			{
				// AI2-G HYPO_LOS (bench diagnostics): the same two checks as D1 answers them, for the line only
				AiProbe::HypoOld old;
				Position oldTarget;
				AiProbe::hypoAmbushNode(pos, !_save->getTileEngine()->canTargetUnit(&origin, tile, &oldTarget, _aggroTarget, false, _unit, foeFix())
					&& !getSpottingUnits(pos));
			}
			if (!_save->getTileEngine()->canTargetUnit(&origin, tile, &target, _aggroTarget, false, _unit, foeFix()) && !getSpottingUnits(pos))
			{
				AiProbe::ambushNode(2);
				const int reach = reachCostAt(pos);
				if (reach >= 0)
				{
					// BEST_CELL REACHCOST: the most this node can score; one that cannot beat the best (or tie it, when ties
					// are drawn) needs neither its own nor the enemy's path search
					const int most = BASE_SYSTEMATIC_SUCCESS - reach + (_save->getTileEngine()->faceWindow(pos) != -1 ? COVER_BONUS : 0);
					if (b2 ? ((int)cands.size() >= AMBUSH_CANDS && most < cands.back().score)
						: (most < bestScore || (most == bestScore && !(ambBest && bestScore > 0))))
						continue;
				}
				AiProbe::ambushMark();
				calculateKnownOccupantV2(pos, ko2, _ko2AmbHits);
				int ambushTUs = reach >= 0 ? reach : _save->getPathfinding()->getTotalTUCost();
				// make sure we can move here
				const bool ownPath = _save->getPathfinding()->getStartDirection() != -1 || _save->getPathfinding()->atDestination();
				AiProbe::ambushOwn(ownPath, ambushTUs, _save->getPathfinding()->getExpanded());
				if (ownPath)
				{
					AiProbe::ambushNode(3);
					int score = BASE_SYSTEMATIC_SUCCESS;
					score -= ambushTUs;

					// make sure our enemy can reach here too.
					// V2: the memo is asked about the tile the enemy's search would end on (Pathfinding::finalPositionFor), not the node:
					// a walker's search to a node over empty air goes to the ground under it (GUNS 2352: verify 173, bad 9 under V1).
					// A destination calculate() refuses before searching is no path there as well.
					bool memoNoPath = false;
					if (!enemyReach.empty())
					{
						const auto end = _save->getPathfinding()->finalPositionFor(_aggroTarget, pos, BAM_NORMAL);
						memoNoPath = !end || !enemyReach[_save->getTileIndex(*end)];
					}
					if (memoNoPath && (memo == 1 || o5))
					{
						AiProbe::ambushMemoNode(pos, true, false, ambushTUs, score, bestScore);
						if (o5)
						{
							_save->getPathfinding()->settleWitness(_aggroTarget);
						}
						continue;
					}
					AiProbe::ambushMark();
					_save->getPathfinding()->calculate(_aggroTarget, pos, BAM_NORMAL);

					const bool enemyPath = _save->getPathfinding()->getStartDirection() != -1;
					AiProbe::ambushEnemy(pos, enemyPath, _save->getPathfinding()->getTotalTUCost(), (int)_save->getPathfinding()->getPath().size(),
						_save->getPathfinding()->getExpanded(), ambushTUs, score, bestScore);
					if (memoNoPath)
					{
						AiProbe::ambushMemoNode(pos, false, enemyPath, ambushTUs, score, bestScore);
					}
					else if (o5 && !enemyPath && enemyReach.empty())
					{
						enemyReach = _save->getPathfinding()->componentTiles();
					}
					else if (memo && !enemyPath && enemyReach.empty())
					{
						enemyReach = _save->getPathfinding()->closedTiles();
					}
					if (enemyPath)
					{
						// ideally we'd like to be behind some cover, like say a window or a low wall.
						const bool cover = _save->getTileEngine()->faceWindow(pos) != -1;
						if (cover)
						{
							score += COVER_BONUS;
						}
						AiProbe::traceTile(_unit, "ambush", pos, score);
						if (cellProf)
						{
							cellReal.emplace_back(_save->getTileIndex(pos), score);
						}
						bool taken = score > bestScore;
						if (ambBest)
						{
							// BEST_CELL AMB_BEST: the k-th node of an equal best score is taken with chance 1/k - each equally likely,
							// not the first in the map file's order
							if (taken)
								ambTies = 1;
							else if (score == bestScore && bestScore > 0)
								taken = RNG::generate(1, ++ambTies) == 1;
						}
						AiProbe::ambushScored(score, cover, taken);
						if (b2)
						{
							cands.push_back(AmbCand{ score, Position::distance2d(_aggroTarget->getPosition(), pos), cellIdx, pos,
								(pos == _unit->getPosition()) ? 1 : ambushTUs, _save->getPathfinding()->copyPath() });
							std::stable_sort(cands.begin(), cands.end(), [](const AmbCand &x, const AmbCand &y)
								{ return x.score != y.score ? x.score > y.score : x.dist != y.dist ? x.dist < y.dist : x.order < y.order; });
							if ((int)cands.size() > AMBUSH_CANDS)
								cands.pop_back();
						}
						if (taken)
						{
							path = _save->getPathfinding()->copyPath();
							bestScore = score;
							_ambushTUs = (pos == _unit->getPosition()) ? 1 : ambushTUs;
							_ambushAction.target = pos;
							if (bestScore > FAST_PASS_THRESHOLD && !ambBest)
							{
								if (!b2)
								{
									fastPass = true;
									cellBreak = cellIdx;
									break;
								}
							}
						}
					}
				}
			}
		}
		if (cellProf)
		{
			AiProbe::CellStat s;
			s.ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - cellT0).count();
			s.threshold = FAST_PASS_THRESHOLD;
			s.scanned = (int)cellReal.size();
			for (const auto &c : cellReal) s.passed += c.second > FAST_PASS_THRESHOLD ? 1 : 0;
			s.breakAt = cellBreak;
			s.chosen = bestScore > 0 ? bestScore : INT_MIN;
			CellCtx c;
			c.ko2 = ko2;
			c.origin = origin;
			cellShadow(s, cellReal, true, c);
			AiProbe::cellSearch(_save, _unit, "amb", s);
		}
		// step 3 B2 (L2S3): the candidates in order - the first with a facing is the ambush
		if (b2)
		{
			bestScore = 0;
			_ambushTUs = 0;
			_ambushAction.finalFacing = -1;
			for (size_t k = 0; k < cands.size(); ++k)
			{
				const int facing = ambushFacing(cands[k].pos, cands[k].path);
				if (facing >= 0)
				{
					bestScore = cands[k].score;
					_ambushTUs = cands[k].tus;
					_ambushAction.target = cands[k].pos;
					_ambushAction.finalFacing = facing;
					break;
				}
			}
		}
		AiProbe::hypoEnd(_unit, "ambush", bestScore > 0, _ambushAction.target, bestScore);

		if (bestScore > 0)
		{
			AiProbe::ambushEnd(true, bestScore, _ambushAction.target, _ambushTUs, fastPass);
			_probeScore = bestScore;
			_ambushAction.type = BA_WALK;
			_ko2AmbChosenTarget = ko2;
			// i should really make a function for this
			origin = _ambushAction.target.toVoxel() +
				// 4 because -2 is eyes and 2 below that is the rifle (or at least that's my understanding)
				Position(8,8, _unit->getHeight() + _unit->getFloatHeight() - _save->getTile(_ambushAction.target)->getTerrainLevel() - 4);
			Position currentPos = _aggroTarget->getPosition();
			_save->getPathfinding()->setUnit(_aggroTarget);
			size_t tries = b2 ? 0 : path.size(); // step 3 B2 (L2S3): the enemy's facing is found above
			AiProbe::hypoBegin(_unit, "facing", _spottingEnemies);
			// hypothetically walk the target through the path.
			while (tries > 0)
			{
				currentPos = _save->getPathfinding()->getTUCost(currentPos, path.back(), _aggroTarget, 0, BAM_NORMAL).pos;
				path.pop_back();
				Tile *tile = _save->getTile(currentPos);
				Position target;
				// do a virtual fire calculation
				if (_save->getTileEngine()->canTargetUnit(&origin, tile, &target, _unit, false, _aggroTarget, foeFix()))
				{
					// if we can virtually fire at the hypothetical target, we know which way to face.
					_ambushAction.finalFacing = _save->getTileEngine()->getDirectionTo(_ambushAction.target, currentPos);
					break;
				}
				--tries;
			}
			AiProbe::hypoEnd(_unit, "facing", tries > 0, currentPos, _ambushAction.finalFacing);
			if (_traceAI)
			{
				Log(LOG_INFO) << "Ambush estimation will move to " << _ambushAction.target;
			}
			return;
		}
	}
	AiProbe::ambushEnd(false, bestScore, _ambushAction.target, _ambushTUs, fastPass);
	if (_traceAI)
	{
		Log(LOG_INFO) << "Ambush estimation failed";
	}
}

/**
 * Step 3 B3 (L2S3): the enemy ambusher staying on its tile (think, walk.self). The action becomes BA_TURN to the ambush's facing when
 * the whole turn (the armor's cost for the steps, as UnitTurnBState charges it) leaves the reaction snapshot of the weapon TileEngine
 * reacts with affordable (time units, energy); no snapshot to keep (no firearm, ammo or snapshot) - no turn. No kneeling (B4 is not
 * done), no random numbers.
 */
void AIModule::ambushTurn(BattleAction *action)
{
	Position v;
	Pathfinding::directionToVector(action->finalFacing, &v);
	const Position to = _unit->getPosition() + v;
	const int cost = _unit->getTurnCostTo(to);
	BattleItem *w = _unit->getMainHandWeapon(true, true); // as reserveAffordable: the weapon TileEngine reacts with
	BattleActionCost snap(BA_SNAPSHOT, _unit, w);
	const bool canSnap = w && w->getRules()->getBattleType() == BT_FIREARM && _save->canUseWeapon(w, _unit, false, BA_SNAPSHOT)
		&& w->getAmmoForAction(BA_SNAPSHOT) && snap.Time > 0;
	snap.Time += cost;
	const bool pays = canSnap && snap.haveTU();
	if (pays)
	{
		action->type = BA_TURN;
		action->target = to;
		action->kneel = false;
	}
}

/**
 * Step 3 B2 (L2S3): setupAmbush's facing walk (the same steps as there) for one node: the target walks its path to the node (stored
 * reversed) and the first tile on it this unit standing on the node has a line to gives the facing; -1 - none on the whole way.
 */
int AIModule::ambushFacing(Position at, std::vector<int> path)
{
	Position origin = at.toVoxel() +
		Position(8,8, _unit->getHeight() + _unit->getFloatHeight() - _save->getTile(at)->getTerrainLevel() - 4);
	Position currentPos = _aggroTarget->getPosition();
	_save->getPathfinding()->setUnit(_aggroTarget);
	for (size_t tries = path.size(); tries > 0; --tries)
	{
		currentPos = _save->getPathfinding()->getTUCost(currentPos, path.back(), _aggroTarget, 0, BAM_NORMAL).pos;
		path.pop_back();
		Tile *tile = _save->getTile(currentPos);
		Position target;
		if (_save->getTileEngine()->canTargetUnit(&origin, tile, &target, _unit, false, _aggroTarget, foeFix()))
		{
			return _save->getTileEngine()->getDirectionTo(at, currentPos);
		}
	}
	return -1;
}

/**
 * Try to set up a combat action
 * This will either be a psionic, grenade, or weapon attack,
 * or potentially just moving to get a line of sight to a target.
 * Fills out the _attackAction with useful data.
 */
void AIModule::setupAttack_r2()
{
	_attackAction.type = BA_RETHINK;
	_psiAction.type = BA_NONE;
	_evalChosen = false;
	_ffThrow = false;

	bool sniperAttack = false;

	// AI3-F (bench): OXCE_AI_BOT_SPECIAL - PLAYER-BOT special actions (OXCE_AI_CAREFUL): countKnownTargets counts for the
	// hostile side only, so the bot asks psi and the waypoint launcher when its side honestly knows a hostile (seen now, or
	// remembered under FAIR_KNOWLEDGE); asked only with such a weapon, so without one the bot's path is the old one; sniper
	// stays as it was. Off - as before.
	static const bool botSpecialOn = AiProbe::param("OXCE_AI_BOT_SPECIAL", 0) != 0;
	bool botSpecial = false;
	if (botSpecialOn && !_knownEnemies && AiProbe::careful(_unit) && (_blaster || _unit->getUtilityWeapon(BT_PSIAMP)))
	{
		for (auto* bu : *_save->getUnits())
		{
			if (bu->getFaction() != FACTION_HOSTILE || bu->isOut())
			{
				continue;
			}
			Position mem;
			int dir = 0;
			if (bu->getVisible() || (AiProbe::fairKnowledge() && bu->getAiSeen(_unit->getFaction(), mem, dir)))
			{
				botSpecial = true;
				break;
			}
		}
	}

	// if enemies are known to us but not necessarily visible, we can attack them with a blaster launcher or psi or a sniper attack.
	if (_knownEnemies || botSpecial)
	{
		const ProbeMark psiMark = probeMark('s');
		const bool psi = psiAction();
		probeSlot('s', "psi", psiMark);
		if (psi)
		{
			// at this point we can save some time with other calculations - the unit WILL make a psionic attack this turn.
			return;
		}
		if (_blaster)
		{
			const ProbeMark mark = probeMark('x');
			wayPointAction();
			probeSlot('x', "waypoint", mark);
		}
		else if (!botSpecial && _unit->getUnitRules()) // xcom soldiers (under mind control) lack unit rules!
		{
			// don't always act on spotter information unless modder says so
			if (RNG::percent(_unit->getUnitRules()->getSniperPercentage()))
			{
				const ProbeMark mark = probeMark('x');
				sniperAttack = sniperAction();
				probeSlot('x', "sniper", mark);
			}
		}
	}

	// the bench's evaluator weighs every reachable tile itself: neither the nearest-target shot nor findFirePoint after it
	if (!sniperAttack && _rifle && AiProbe::evalFire(_unit))
	{
		const ProbeMark mark = probeMark('x');
		const bool evaluated = evalFireAction();
		probeSlot('x', "eval", mark);
		if (evaluated)
		{
			return;
		}
	}

	// if we CAN see someone, that makes them a viable target for "regular" attacks.
	// This is skipped if sniperAction has already chosen an attack action
	// step 4 D1/D3 (L2S4): the soldier the nearest-target pick took - the one a close-range enemy unit walks toward (approachWalk)
	BattleUnit *approachTo = nullptr;
	if (!sniperAttack && selectNearestTarget())
	{
		approachTo = _aggroTarget;
		_o4Target = approachTo; // R2 step 4
		// L5 (071, the case left open by K3): what the shot had before the roll, in case the blow it gave the gun up for
		// cannot be struck or charged to (meleeAction finds no way); the roll and its RNG stay as they were
		const bool bothWeapons = _melee && _rifle;
		const BattleAction beforeRoll = _attackAction;
		BattleUnit *const rollTarget = _aggroTarget;
		BattleUnit *const rollCharging = _unit->getCharging();
		std::vector<int> rollReach;
		std::vector<int> rollReachCost;
		const int rollTuMax = _reachableTuMax, rollEnergyMax = _reachableEnergyMax;
		if (bothWeapons)
		{
			rollReach = _reachableWithAttack;
			rollReachCost = _reachCost;
		}
		// if we have both types of weapon, make a determination on which to use.
		if (_melee && _rifle)
		{
			selectMeleeOrRanged();
		}
		const bool meleeRolled = bothWeapons && _melee && !_rifle;
		if (_grenade)
		{
			const ProbeMark mark = probeMark('x');
			grenadeAction();
			probeSlot('x', "grenade", mark);
		}
		if (_melee)
		{
			const ProbeMark mark = probeMark('x');
			// AI3-F (bench): OXCE_AI_BOT_WP_MELEE - a lawful waypoint launch the bot chose (U-71) is not overwritten by a
			// charge: melee wins only with a blow it can strike now (the target adjacent, BA_HIT), else the launch and its
			// target stay as they were (the charge's side effects undone). Off - as before.
			static const bool wpMeleeOn = AiProbe::param("OXCE_AI_BOT_WP_MELEE", 0) != 0;
			const bool keepLaunch = wpMeleeOn && AiProbe::careful(_unit) && _attackAction.type == BA_LAUNCH;
			const BattleAction launch = _attackAction;
			BattleUnit *const launchTarget = _aggroTarget;
			BattleUnit *const charging = _unit->getCharging();
			meleeAction();
			if (keepLaunch)
			{
				if (_attackAction.type == BA_HIT)
				{
					AiProbe::note(_unit, "wpmelee.hit");
				}
				else
				{
					AiProbe::note(_unit, _attackAction.type == BA_LAUNCH ? "wpmelee.keep" : "wpmelee.keep.charge");
					_attackAction = launch;
					_aggroTarget = launchTarget;
					_unit->setCharging(charging);
				}
			}
			probeSlot('x', "melee", mark);
		}
		if (meleeRolled && _melee && _attackAction.type == BA_RETHINK && !_ffThrow)
		{
			// L5: the blow chosen by the roll has no target to strike or to charge to - the gun is taken back, with the
			// target, the plan and the reachable tiles it had (as if the roll had chosen it); a blow or charge found stays
			_melee = false;
			_rifle = true;
			_attackAction = beforeRoll;
			_aggroTarget = rollTarget;
			_unit->setCharging(rollCharging);
			_reachableWithAttack = rollReach;
			_reachCost = rollReachCost;
			_reachableTuMax = rollTuMax;
			_reachableEnergyMax = rollEnergyMax;
		}
		if (_rifle)
		{
			const ProbeMark mark = probeMark('x');
			projectileAction();
			// L4 (063): no mode of the shot at the nearest target - the other targets the unit sees; not over a throw
			// the grenade branch left for ffThrowOrShot
			if (_attackAction.type == BA_RETHINK && _aggroTarget && !_ffThrow)
			{
				projectileOtherTargets();
			}
			probeSlot('x', "shot", mark);
		}
		if (_ffThrow)
		{
			ffThrowOrShot();
		}
	}

	if (_attackAction.type != BA_RETHINK)
	{
		if (_traceAI)
		{
			if (_attackAction.type != BA_WALK)
			{
				Log(LOG_INFO) << "Attack estimation desires to shoot at " << _attackAction.target;
			}
			else
			{
				Log(LOG_INFO) << "Attack estimation desires to move to " << _attackAction.target;
			}
		}
		return;
	}
	else if (firePointRoll(approachTo)) // R2 step 4 A2: the roll as before, or the enemy sees the target
	{
		// if enemies can see us, or if we're feeling lucky, we can try to spot the enemy.
		const ProbeMark mark = probeMark('x');
		// A2 looks for a point at the soldier the unit sees (keep); the roll's search as before (the closest known one)
		const bool found = _o4Search ? findFirePoint_r2(approachTo) : findFirePoint_r2();
		probeSlot('x', "firepoint", mark);
		if (found)
		{
			if (_traceAI)
			{
				Log(LOG_INFO) << "Attack estimation desires to move to " << _attackAction.target;
			}
			return;
		}
	}
	// step 4 D1/D3 (L2S4): an enemy unit whose attacks reach no farther than 3 tiles (melee blows; a "spear" - a firearm of range 1-3)
	// has no blow, shot or point it strikes from this turn - it walks toward the soldier it sees, as far as this turn goes
	if (foeFix() && approachTo && !approachTo->isOut() && !_ffThrow && _attackAction.type == BA_RETHINK)
	{
		const int close = closeOnly();
		if (close != 0 && approachWalk(approachTo, close))
		{
			return;
		}
	}
	if (_traceAI)
	{
		Log(LOG_INFO) << "Attack estimation failed";
	}
}

/**
 * Step 4 (L2S4): how far this unit's attacks reach, by the flags think set for this decision. 1 - melee blows only: no firearm, blaster
 * or psi amp in hand or built in (D1, D2's units are the narrower AI2-H5 "pure"); 2 - the weapon in hand is a firearm of range 3 tiles
 * at most, without waypoints (D3, the mod's "spears": battleType 1, maxRange 1..3); 0 - otherwise.
 */
int AIModule::closeOnly() const
{
	if (_blaster)
		return 0;
	if (_melee && !_rifle)
		return !_unit->getUtilityWeapon(BT_FIREARM) && !_unit->getUtilityWeapon(BT_PSIAMP) ? 1 : 0;
	const BattleItem *w = _attackAction.weapon;
	if (_rifle && w && w->getRules()->getBattleType() == BT_FIREARM && w->getCurrentWaypoints() == 0 && w->getRules()->getMaxRange() <= 3)
		return 2;
	return 0;
}

/**
 * Step 4 D1/D3 (L2S4): the enemy unit of closeOnly() found no blow, shot or point this turn and walks toward the target it sees, to
 * where its side knows the target to be (knownPlace; never seen - no walk). The path is the walk's own (Pathfinding::calculate in the
 * unit's movement) to a free tile next to that place - the nearest to the unit first, up to three tried, the search capped at four
 * turns of the unit's time units; the walk is the first steps of it the unit pays now (time units and energy), it stops before a tile a
 * blast is expected on, and it faces the target. No charge: a soldier seen on the way stops it, as any walk. No random numbers.
 * @return true - _attackAction is that walk.
 */
/**
 * Step 4 fairness (L2S4b, R-970): may the unit stand on the cell, by what its side knows? The terrain tests of
 * SavedBattleGame::setUnitPosition (test only); a unit standing there counts only as the path finder counts it (Pathfinding::isBlocked,
 * O_FLOOR): the unit's own side, or one spotted this turn (UPSTREAM_SPOT: by the side; otherwise by this unit). A soldier the side has
 * not spotted does not make the cell taken - the walk finds him, as every path does.
 */
bool AIModule::approachCell(Position position) const
{
	const int size = _unit->getArmor()->getSize() - 1;
	Position zOffset(0, 0, 0);
	for (int x = size; x >= 0; x--)
	{
		for (int y = size; y >= 0; y--)
		{
			Tile *t = _save->getTile(position + Position(x, y, 0) + zOffset);
			if (t == 0)
				return false;
			const BattleUnit *u = t->getUnit();
			if (u && u != _unit && !u->isOut())
			{
				const std::vector<BattleUnit*> &spotted = _unit->getUnitsSpottedThisTurn();
				const bool known = u->getFaction() == _unit->getFaction()
					|| (AiProbe::upstreamSpot() ? u->getTurnsSinceSpottedByFaction(_unit->getFaction()) == 0
						: std::find(spotted.begin(), spotted.end(), u) != spotted.end());
				if (known)
					return false;
			}
			if (t->getTUCost(O_OBJECT, _unit->getMovementType()) == Pathfinding::INVALID_MOVE_COST ||
				(t->hasNoFloor(_save) && _unit->getMovementType() != MT_FLY) ||
				(t->getMapData(O_OBJECT) && t->getMapData(O_OBJECT)->getBigWall() && t->getMapData(O_OBJECT)->getBigWall() <= 3))
				return false;
			// move up to the next level (desert and seabed terrains), as setUnitPosition does
			if (t->getTerrainLevel() == -24)
			{
				zOffset.z += 1;
				x = size;
				y = size + 1;
			}
		}
	}
	if (size > 0)
	{
		Pathfinding *pf = _save->getPathfinding();
		pf->setUnit(_unit);
		for (int dir = 2; dir <= 4; ++dir)
		{
			if (pf->isBlockedDirection(_unit, _save->getTile(position + zOffset), dir))
				return false;
		}
	}
	return true;
}

bool AIModule::approachWalk(BattleUnit *target, int close)
{
	if (!_unit->getArmor()->allowsMoving())
		return false;
	Position kp;
	int kdir = 0;
	const int kind = knownPlace(target, "approach", kp, kdir);
	if (kind == 2)
		return false;
	const Position dest = kind == 1 ? kp : target->getPosition();
	const Position from = _unit->getPosition();
	// the free tiles next to the place (the target's own column left out), the nearest to the unit first, then the window's order
	const int size = _unit->getArmor()->getSize();
	const int sizeTarget = target->getArmor()->getSize();
	std::vector<std::pair<int, Position>> cells;
	for (int z = -1; z <= 1; ++z)
	{
		for (int x = -size; x <= sizeTarget; ++x)
		{
			for (int y = -size; y <= sizeTarget; ++y)
			{
				if (x >= 0 && x < sizeTarget && y >= 0 && y < sizeTarget)
					continue;
				const Position c = dest + Position(x, y, z);
				if (_save->getTile(c))
					cells.emplace_back(Position::distanceSq(from, c), c);
			}
		}
	}
	std::stable_sort(cells.begin(), cells.end(), [](const std::pair<int, Position> &a, const std::pair<int, Position> &b) { return a.first < b.first; });
	for (const auto &c : cells)
	{
		if (c.second == from)
			return false; // it stands next to the place already
	}
	Pathfinding *pf = _save->getPathfinding();
	const int cap = std::min(1000, 4 * _unit->getBaseStats()->tu);
	std::vector<int> path;
	int tried = 0;
	for (const auto &c : cells)
	{
		if (tried >= 3)
			break;
		if (!approachCell(c.second) || _save->getTile(c.second)->getDangerous())
			continue;
		++tried;
		pf->calculate(_unit, c.second, BAM_NORMAL, nullptr, cap);
		if (pf->getStartDirection() != -1)
		{
			path = pf->getPath();
			pf->abortPath();
			break;
		}
		pf->abortPath();
	}
	if (path.empty())
	{
		return false;
	}
	// the steps it pays now (paths are stored in reverse order: the first step at the back)
	Position at = from, end = from;
	int tu = 0, en = 0, steps = 0;
	for (auto it = path.rbegin(); it != path.rend(); ++it)
	{
		const PathfindingStep st = pf->getTUCost(at, *it, _unit, 0, BAM_NORMAL);
		if (st.cost.time == Pathfinding::INVALID_MOVE_COST)
			break;
		if (tu + st.cost.time > _unit->getTimeUnits() || en + st.cost.energy > _unit->getEnergy())
			break;
		const Tile *t = _save->getTile(st.pos);
		if (!t || t->getDangerous())
			break;
		tu += st.cost.time;
		en += st.cost.energy;
		at = st.pos;
		end = at;
		++steps;
	}
	if (steps == 0 || end == from)
	{
		return false;
	}
	_attackAction.type = BA_WALK;
	_attackAction.target = end;
	_attackAction.run = false;
	_attackAction.finalFacing = _save->getTileEngine()->getDirectionTo(end, dest);
	_aggroTarget = target;
	return true;
}

/**
 * R2 step 4 A2: may setupAttack look for a fire point - the enemy is spotted or the aggression roll falls (the roll thrown as before,
 * only when not spotted), or (the enemy's) it sees the soldier its nearest pick took. Not for a unit whose attacks reach no farther
 * than 3 tiles: its walk is step 4's D1/D3 approach. _o4Search: only the last asked it.
 */
bool AIModule::firePointRoll(BattleUnit *seen)
{
	_o4Search = false;
	if (_spottingEnemies || _unit->getAggression() < RNG::generate(0, 3))
	{
		return true;
	}
	if (foeFix() && seen && !seen->isOut() && closeOnly() == 0)
	{
		_o4Search = true;
		return true;
	}
	return false;
}

/**
 * R2 step 4 E3: the enemy unit sees the target, has no shot, no fire point and no walk planned, and the mode is patrol: a step toward
 * where its side knows the target to be (knownPlace; never seen - none). Among the tiles reachable now (findReachable, time units and
 * energy) those at least 2 tiles nearer, not marked dangerous, where the unit may stand by what its side knows (approachCell), not onto
 * the target's place; the nearest first (ties: the reachable order); of the first three the first no more soldiers see
 * (getSpottingUnits) than its own tile. No random numbers. Not a "find fire point" walk (_o4Step): it counts as an action.
 * @return true - _attackAction is that walk.
 */
bool AIModule::approachStep(BattleUnit *target)
{
	if (!_unit->getArmor()->allowsMoving())
		return false;
	Position kp;
	int kdir = 0;
	const int kind = knownPlace(target, "approach", kp, kdir);
	if (kind == 2)
		return false;
	const Position dest = kind == 1 ? kp : target->getPosition();
	const Position from = _unit->getPosition();
	const int distFrom = Position::distance2d(from, dest);
	const int us = _unit->getArmor()->getSize(), ts = target->getArmor()->getSize();
	std::vector<std::pair<int, Position>> cells;
	for (int index : _reachable)
	{
		const Position pos = _save->getTileCoords(index);
		const int d = Position::distance2d(pos, dest);
		if (pos == from || d > distFrom - 2)
			continue;
		// never onto the place the side knows the target at (approachCell counts a soldier only this unit spotted)
		if (pos.z == dest.z && pos.x < dest.x + ts && dest.x < pos.x + us && pos.y < dest.y + ts && dest.y < pos.y + us)
			continue;
		const Tile *t = _save->getTile(pos);
		if (!t || t->getDangerous() || !approachCell(pos))
			continue;
		cells.emplace_back(d, pos);
	}
	std::stable_sort(cells.begin(), cells.end(), [](const std::pair<int, Position> &a, const std::pair<int, Position> &b) { return a.first < b.first; });
	const int spotHere = getSpottingUnits(from);
	int tried = 0;
	for (const auto &c : cells)
	{
		if (tried >= 3)
			break;
		++tried;
		if (getSpottingUnits(c.second) > spotHere)
			continue;
		_attackAction.type = BA_WALK;
		_attackAction.target = c.second;
		_attackAction.run = false;
		_attackAction.finalFacing = _save->getTileEngine()->getDirectionTo(c.second, dest);
		_aggroTarget = target;
		_o4Step = true;
		return true;
	}
	return false;
}

/**
 * Attempts to find cover, and move toward it.
 * The idea is to check within a 11x11 tile square for a tile which is not seen by our aggroTarget.
 * If there is no such tile, we run away from the target.
 * Fills out the _escapeAction with useful data.
 */
void AIModule::setupEscape_r2()
{
	AiProbe::escapeBegin(_unit);
	AiProbe::hypoBegin(_unit, "escape", _spottingEnemies);
	int unitsSpottingMe = getSpottingUnits(_unit->getPosition());
	int currentTilePreference = 15;
	int tries = -1;
	bool coverFound = false;
	selectNearestTarget(true); // AI2-H h8: a remembered target is taken at its remembered place
	_escapeTUs = 0; _escapeEnergy = 0;
	// U3 escape plan contract: every way out of here writes _escapeAction (a walk or BA_RETHINK), so this is its provenance
	_escapePlan.valid = true;
	_escapePlan.turn = _save->getTurn();
	_escapePlan.side = (int)_save->getSide();
	_escapePlan.origin = _unit->getPosition();
	_escapePlan.aggro = _aggroTarget;

	// AI2-H FAIR KNOWLEDGE: the distance to the target where this side knows it to be
	const Position escapeAggroAt = _aggroTarget ? knownPos(_aggroTarget, "escape") : Position(-1, -1, -1);
	int dist = _aggroTarget ? Position::distance2d(_unit->getPosition(), escapeAggroAt) : 0;

	int bestTileScore = -100000;
	int score = -100000;
	Position bestTile(0, 0, 0);
	bool run = false;
	// L3 (065): a try that runs is checked against the tiles a run reaches with the time and energy the unit has, the
	// walking ones against _reachable as before; the running list is found once, on the first try that runs
	std::vector<int> runReach;
	bool runReachFound = false;

	Tile *tile = 0;

	// weights of various factors in choosing a tile to which to withdraw
	const int EXPOSURE_PENALTY = 10;
	const int FIRE_PENALTY = 40;
	const int BASE_SYSTEMATIC_SUCCESS = 100;
	const int BASE_DESPERATE_SUCCESS = 110;
	const int FAST_PASS_THRESHOLD = 100; // a score that's good enough to quit the while loop early; it's subjective, hand-tuned and may need tweaking
	const int GAP_PENALTY = 60; // per enemy seen within 2 tiles of the tile, the careful bot only (OXCE_AI_GAP)
	const int TURRET_PENALTY = 100; // per known turret with a line of fire to the tile at any distance, the careful bot only (OXCE_AI_TURRET)

	std::vector<Position> randomTileSearch = _save->getTileSearch();
	RNG::shuffle(randomTileSearch);
	// CELL_PROF (bench, passive): the loop's time, the tiles it scored, where it quit; no shadow - its later tries are random
	const bool cellProf = AiProbe::cellProf();
	int cellScored = 0, cellPassed = 0;
	const auto cellT0 = cellProf ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
	// BEST_CELL ESC_BEST (bench): the stay try and the whole window are scored with no quit over the threshold; the random
	// run (tries 121 and on) only while nothing passed it, and it quits on the first that does, as before
	const bool escBest = (bestCellBits() & AiProbe::BC_ESC_BEST) != 0;

	while (tries < 150 && !coverFound)
	{
		if (escBest && tries >= 121 && bestTileScore > FAST_PASS_THRESHOLD)
		{
			coverFound = true;
			break;
		}
		_escapeAction.target = _unit->getPosition(); // start looking in a direction away from the enemy
		// the careful bot runs by the player's rule (small units may), the AI by its own (armor must allow)
		_escapeAction.run = _unit->getArmor()->allowsRunning(AiProbe::careful(_unit) && _unit->isSmallUnit()) && (tries & 1); // every odd try, i.e. roughly 50%

		if (!_save->getTile(_escapeAction.target))
		{
			_escapeAction.target = _unit->getPosition(); // cornered at the edge of the map perhaps?
		}

		score = 0;

		if (tries == -1)
		{
			// you know, maybe we should just stay where we are and not risk reaction fire...
			// or maybe continue to wherever we were running to and not risk looking stupid
			if (_save->getTile(_unit->lastCover) != 0)
			{
				_escapeAction.target = _unit->lastCover;
			}
		}
		else if (tries < 121)
		{
			// looking for cover
			_escapeAction.target.x += randomTileSearch[tries].x;
			_escapeAction.target.y += randomTileSearch[tries].y;
			score = BASE_SYSTEMATIC_SUCCESS;
			if (_escapeAction.target == _unit->getPosition())
			{
				if (unitsSpottingMe > 0)
				{
					// maybe don't stay in the same spot? move or something if there's any point to it?
					_escapeAction.target.x += RNG::generate(-20,20);
					_escapeAction.target.y += RNG::generate(-20,20);
				}
				else
				{
					score += currentTilePreference;
				}
			}
		}
		else
		{
			if (tries == 121)
			{
				if (_traceAI)
				{
					Log(LOG_INFO) << "best score after systematic search was: " << bestTileScore;
				}
			}

			score = BASE_DESPERATE_SUCCESS; // ruuuuuuun
			_escapeAction.target = _unit->getPosition();
			_escapeAction.target.x += RNG::generate(-10,10);
			_escapeAction.target.y += RNG::generate(-10,10);
			_escapeAction.target.z = _unit->getPosition().z + RNG::generate(-1,1);
			if (_escapeAction.target.z < 0)
			{
				_escapeAction.target.z = 0;
			}
			else if (_escapeAction.target.z >= _save->getMapSizeZ())
			{
				_escapeAction.target.z = _unit->getPosition().z;
			}
		}

		tries++;

		// THINK, DAMN YOU
		tile = _save->getTile(_escapeAction.target);
		int distanceFromTarget = _aggroTarget ? Position::distance2d(escapeAggroAt, _escapeAction.target) : 0;
		// Farther from the target positive, closer negative, same distance 0
		// (it was |distanceFromTarget - dist| * 10 added in both branches)
		score += (distanceFromTarget - dist) * 10;
		int spotters = 0;
		if (!tile)
		{
			score = -100001; // no you can't quit the battlefield by running off the map.
			AiProbe::escapeProbe(_unit, 2);
		}
		else
		{
			// the escape audit (OXCE_AI_ESCAPEPROF) counts the traces and the time spent on a tile dropped as unreachable right after
			AiProbe::escapeMark();
			if (_escapeAction.run && !runReachFound)
			{
				runReach = _save->getPathfinding()->findReachable(_unit, BattleActionCost(), BAM_RUN);
				runReachFound = true;
			}
			const std::vector<int> &reach = _escapeAction.run ? runReach : _reachable;
			const bool inReach = std::find(reach.begin(), reach.end(), _save->getTileIndex(_escapeAction.target)) != reach.end();
			if (!inReach && AiProbe::escapeReachFirst())
			{
				// ESCAPE_REACH_FIRST_V1 (stand only, OXCE_AI_ESCAPE_REACH_FIRST): the unreachable tile is dropped before the enemies'
				// lines of fire to it are traced - getSpottingUnits is const and touches no RNG, the tile would be dropped right after
				// the traces anyway, so the reachable tiles score the same and the same tile is chosen (audit п. 12-13). Without the
				// flag the traces come first, as in OXCE (std::find above is a pure read of _reachable, its place changes nothing)
				AiProbe::escapeSkipped();
				AiProbe::escapeProbe(_unit, 0);
				continue;
			}
			spotters = getSpottingUnits(_escapeAction.target);
			AiProbe::escapeProbe(_unit, inReach ? 1 : 0);
			if (!inReach)
				continue; // just ignore unreachable tiles

			if (_spottingEnemies || spotters)
			{
				if (_spottingEnemies <= spotters)
				{
					score -= (1 + spotters - _spottingEnemies) * EXPOSURE_PENALTY; // that's for giving away our position
				}
				else
				{
					score += (_spottingEnemies - spotters) * EXPOSURE_PENALTY;
				}
			}
			if (tile->getFire())
			{
				score -= FIRE_PENALTY;
			}
			if (tile->getDangerous())
			{
				score -= BASE_SYSTEMATIC_SUCCESS;
			}
			// the careful bot does not take cover next to an enemy it sees: melee comes to the back on the enemy turn (OXCE_AI_GAP)
			score -= AiProbe::closeEnemies(_save, _unit, _escapeAction.target) * GAP_PENALTY;
			score -= AiProbe::turretsSeeing(_save, _unit, _escapeAction.target) * TURRET_PENALTY;

			if (_traceAI)
			{
				tile->setMarkerColor(score < 0 ? 3 : (score < FAST_PASS_THRESHOLD/2 ? 8 : (score < FAST_PASS_THRESHOLD ? 9 : 5)));
				tile->setPreview(10);
				tile->setTUMarker(score);
			}

		}

		if (tile)
		{
			AiProbe::traceTile(_unit, "escape", _escapeAction.target, score);
			++cellScored;
			cellPassed += score > FAST_PASS_THRESHOLD ? 1 : 0;
		}
		if (tile && score > bestTileScore)
		{
			// calculate TUs to tile; we could be getting this from findReachable() somehow but that would break something for sure...
			_save->getPathfinding()->calculate(_unit, _escapeAction.target, _escapeAction.getMoveType());
			if (_escapeAction.target == _unit->getPosition() || _save->getPathfinding()->getStartDirection() != -1)
			{
				bestTileScore = score;
				bestTile = _escapeAction.target;
				run = _escapeAction.run;
				_escapeTUs = _save->getPathfinding()->getTotalTUCost();
				{
					// 077 (stand): the energy of this very path, step by step as UnitWalkBState pays it
					_escapeEnergy = 0;
					Position at = _unit->getPosition();
					const std::vector<int> &path = _save->getPathfinding()->getPath();
					for (auto it = path.rbegin(); it != path.rend(); ++it)
					{
						PathfindingStep st = _save->getPathfinding()->getTUCost(at, *it, _unit, 0, _escapeAction.getMoveType());
						if (st.cost.time == Pathfinding::INVALID_MOVE_COST) break;
						_escapeEnergy += st.cost.energy;
						at = st.pos;
					}
				}
				if (_escapeAction.target == _unit->getPosition())
				{
					_escapeTUs = 1;
					_escapeEnergy = 0;
				}
				if (_traceAI)
				{
					tile->setMarkerColor(score < 0 ? 7 : (score < FAST_PASS_THRESHOLD/2 ? 10 : (score < FAST_PASS_THRESHOLD ? 4 : 5)));
					tile->setPreview(10);
					tile->setTUMarker(score);
				}
			}
			_save->getPathfinding()->abortPath();
			if (bestTileScore > FAST_PASS_THRESHOLD && !(escBest && tries < 121)) coverFound = true; // good enough, gogogo
		}
	}
	if (cellProf)
	{
		AiProbe::CellStat s;
		s.ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - cellT0).count();
		s.threshold = FAST_PASS_THRESHOLD;
		s.window = tries + 1; // the tries made: -1 is the stay/last-cover try, 0-120 the window, 121-149 the random run
		s.scanned = cellScored;
		s.passed = cellPassed;
		s.breakAt = coverFound ? tries : -1;
		s.chosen = bestTileScore > -100000 ? bestTileScore : INT_MIN;
		AiProbe::cellSearch(_save, _unit, "esc", s);
	}
	AiProbe::hypoEnd(_unit, "escape", bestTileScore > -100000, bestTile, bestTileScore);
	if (bestTileScore > -100000 && AiProbe::escapeAlt(_unit))
	{
		// ESCAPE_ALT_PROBE (stand only): the reachable tiles next to the chosen one, read only - getSpottingUnits is const
		AiProbe::escapeAltWrite(_save, _unit, _reachable, bestTile, bestTileScore, _escapeTUs, run,
			[this](const Position &p) { return getSpottingUnits(p); });
	}
	_escapeAction.target = bestTile;
	_escapeAction.run = run;
	if (bestTileScore > -100000)
	{
		if (AiProbe::oxceFixes())
		{
			// O13 (BetterAI): the cover is remembered - the search's first try (tries == -1) weighs going on to it, and nothing
			// ever wrote it
			_unit->lastCover = bestTile;
		}
		const int closeNow = AiProbe::closeEnemies(_save, _unit, _unit->getPosition());
		if (closeNow > 0)
		{
			AiProbe::tally(_unit, AiProbe::closeEnemies(_save, _unit, bestTile) < closeNow ? "gap.away" : "gap.stuck");
		}
		const int turretsNow = AiProbe::turretsSeeing(_save, _unit, _unit->getPosition());
		if (turretsNow > 0)
		{
			AiProbe::tally(_unit, AiProbe::turretsSeeing(_save, _unit, bestTile) < turretsNow ? "turret.away" : "turret.stuck");
		}
	}
	if (_traceAI)
	{
		_save->getTile(_escapeAction.target)->setMarkerColor(13);
	}

	if (bestTileScore <= -100000)
	{
		if (_traceAI)
		{
			Log(LOG_INFO) << "Escape estimation failed.";
		}
		_escapeAction.type = BA_RETHINK; // do something, just don't look dumbstruck :P
		return;
	}
	else
	{
		if (_traceAI)
		{
			Log(LOG_INFO) << "Escape estimation completed after " << tries << " tries, " << Position::distance2d(_unit->getPosition(), bestTile) << " squares or so away.";
		}
		_probeScore = bestTileScore;
		_escapeAction.type = BA_WALK;
	}
}

/*
 * counts how many enemies (xcom only) are spotting any given position.
 * @param pos the Position to check for spotters.
 * @return spotters.
 */
int AIModule::getSpottingUnits_r2(const Position& pos) const
{
	// if we don't actually occupy the position being checked, we need to do a virtual LOF check.
	bool checking = pos != _unit->getPosition();
	// R-635 with fairness (Vitali 07.12): since the line to an empty tile is found (TileEngine::canTargetUnit, freeLineSeen),
	// this count saw every live enemy within 20 tiles at its true place, seen by the side or not. The hostile side counts
	// only the units a live unit of its side sees now - for its own tile and for a candidate tile alike. Under the cheat
	// (turn 20+) the side knows all, as before. Bot and civilians: unchanged. No random numbers.
	const bool fair = _unit->getFaction() == FACTION_HOSTILE && !_save->isCheating();
	int tally = 0;
	// step 2 N2 (L2S2): for the enemy, the light of the tile checked - a candidate tile is lit by this unit's own light once it
	// stands there (TileEngine::unitLightPower; shade = 15 - light, Tile::getShade)
	const bool n2 = foeFix();
	int n2Shade = 0;
	if (n2)
	{
		const Tile *n2Tile = _save->getTile(pos);
		n2Shade = n2Tile ? n2Tile->getShade() : 0;
		const int light = checking ? _save->getTileEngine()->unitLightPower(_unit) : 0;
		if (light > 0)
			n2Shade = std::min(n2Shade, std::max(0, 15 - light));
	}
	for (auto* bu : *_save->getUnits())
	{
		if (validTarget(bu, false, false))
		{
			Position kp;
			int kdir = 0;
			int kind = knownPlace(bu, "spotting", kp, kdir);
			if (kind == 2) continue;
			AiKnownPlace known(_save, bu, kind, kp, kdir);
			int dist = Position::distance2d(pos, bu->getPosition());
			// step 2 N2 (L2S2): for the enemy "that soldier can see me" is within its own sight range at this tile's light (the
			// dark/day range of its armor against this unit, as TileEngine::visible reads it), not 20 tiles flat.
			const bool farNew = n2 ? dist * Position::TileXY > sightVoxels(bu, _unit, n2Shade) : dist > 20;
			if (farNew) continue;
			if (fair && !sideSeesNow(bu)) continue;
			Position originVoxel = _save->getTileEngine()->getSightOriginVoxel(bu);
			originVoxel.z -= 2;
			Position targetVoxel;
			{
				AiProbe::escapeTarget(); // the escape audit counts the traces (OXCE_AI_ESCAPEPROF)
			}
			bool line;
			if (checking)
			{
				line = _save->getTileEngine()->canTargetUnit(&originVoxel, _save->getTile(pos), &targetVoxel, bu, false, _unit, foeFix());
			}
			else
			{
				line = _save->getTileEngine()->canTargetUnit(&originVoxel, _save->getTile(pos), &targetVoxel, bu, false);
			}
			if (line)
			{
				tally++;
			}
		}
	}
	return tally;
}

bool AIModule::sideSeesNow(const BattleUnit *target) const
{
	for (auto* bu : *_save->getUnits())
	{
		if (bu->getFaction() == _unit->getFaction() && !bu->isOut())
		{
			const std::vector<BattleUnit*> *vis = bu->getVisibleUnits();
			if (std::find(vis->begin(), vis->end(), target) != vis->end())
			{
				return true;
			}
		}
	}
	return false;
}

/**
 * Selects the nearest known living target we can see/reach and returns the number of visible enemies.
 * This function includes civilians as viable targets.
 * @return viable targets.
 */
int AIModule::selectNearestTarget_r2(bool escape)
{
	int tally = 0;
	_closestDist= 100;
	_aggroTarget = 0;
	Position target;
	const char *cons = escape ? "escape" : "nearest";
	int pickState = AiProbe::FAIR_LEGACY;
	for (auto* bu : *_save->getUnits())
	{
		if (_nearestSkip && std::find(_nearestSkip->begin(), _nearestSkip->end(), bu) != _nearestSkip->end())
			continue; // L4: already tried by projectileOtherTargets
		// AI2-H h8: a geometric ray does not make the side know where a hidden enemy stands now
		int kst = AiProbe::FAIR_LEGACY, kdir = 0, oldPass = -1;
		Position kp;
		const int mode = validTarget(bu, true, true) ? fairNearestMode(bu, escape, cons, kst, kp, kdir, oldPass) : 0;
		AiKnownPlace known(_save, bu, mode == 2 && kp != bu->getPosition() ? 1 : 0, kp, kdir);
		const bool seen = mode != 0 && _save->getTileEngine()->visible(_unit, bu->getTile());
		if (mode == 2)
		{
			AiProbe::fairSel(_unit, bu, cons, kst, oldPass, seen ? 1 : 0, seen ? "mem" : "none", kp);
		}
		if (seen)
		{
			tally++;
			int dist = Position::distance2d(_unit->getPosition(), bu->getPosition());
			if (dist < _closestDist)
			{
				bool valid = false;
				if (_rifle || !_melee)
				{
					BattleAction action;
					action.actor = _unit;
					action.weapon = _attackAction.weapon;
					action.target = bu->getPosition();
					Position origin = _save->getTileEngine()->getOriginVoxel(action, 0);
					// A weapon whose every fire mode is arcing is executed by a parabola
					// (Projectile::calculateThrow -> validateThrow), so the straight ray says nothing about it
					BattleActionType arcType = BA_NONE;
					if (action.weapon)
					{
						bool allArcing = true;
						for (BattleActionType bt : { BA_SNAPSHOT, BA_AUTOSHOT, BA_AIMEDSHOT })
						{
							if (_unit->getActionTUs(bt, action.weapon).Time > 0)
							{
								if (action.weapon->getArcingShot(bt))
								{
									if (arcType == BA_NONE) arcType = bt;
								}
								else
								{
									allArcing = false;
								}
							}
						}
						if (!allArcing) arcType = BA_NONE;
					}
					if (arcType != BA_NONE)
					{
						action.type = arcType;
						Position arcTarget = bu->getPosition().toVoxel() + Position(8, 8, (2 + -bu->getTile()->getTerrainLevel()));
						// the executor's own aim points for a unit (Projectile::calculateThrow): the middle, the feet, the head
						arcTarget.z += bu->getFloatHeight() - 1;
						bool arc = false;
						for (int dz : { bu->getHeight() / 2 + 1, 2, bu->getHeight() - 1 })
						{
							if (_save->getTileEngine()->validateThrow(action, origin, arcTarget + Position(0, 0, dz), _save->getDepth()))
							{
								arc = true;
								break;
							}
						}
						// the straight ray stays as the planner's own rule (nothing new becomes a target)
						const bool arcRay = _save->getTileEngine()->canTargetUnit(&origin, bu->getTile(), &target, _unit, false);
						valid = arc && arcRay;
					}
					else
					{
						valid = _save->getTileEngine()->canTargetUnit(&origin, bu->getTile(), &target, _unit, false);
					}
				}
				else
				{
					if (selectPointNearTarget(bu, _unit->getTimeUnits()))
					{
						valid = knownMeleeFrom(_attackAction.target, bu);
					}
					// step 4 D1 (L2S4): the enemy's melee-only unit keeps a soldier it sees that no blow reaches this turn - setupAttack
					// walks toward it (approachWalk) when no blow, shot or point is found; the escape's pick stays as it was
					if (!valid && !escape && foeFix() && closeOnly() == 1 && knownPos(bu, "approach").x != -1)
					{
						valid = true;
					}
				}
				if (valid)
				{
					_closestDist = dist;
					_aggroTarget = bu;
					pickState = kst;
				}
			}
		}
	}
	if (_aggroTarget)
	{
		AiProbe::fairPick(_unit, _aggroTarget, cons, pickState, pickState == AiProbe::FAIR_LAST_SEEN ? "mem" : "now", tally);
		return tally;
	}

	return 0;
}

/**
 * AI2-H h8 knowledge contract for selectNearestTarget / selectNearestTargetLeeroy (OXCE_AI_FAIR_KNOWLEDGE=1). The ray to the true tile
 * (TileEngine::visible, 360 degrees) decides only for a target the side honestly observes now or knows by the cheat. A direct pick
 * does not take a target the side does not observe now (it has no place to shoot at); the escape takes it at the remembered place.
 * @return 0 - skip, 1 - the old ray to the true tile, 2 - the ray at the remembered place.
 */
int AIModule::fairNearestMode_r2(BattleUnit *bu, bool escape, const char *cons, int &state, Position &mem, int &dir, int &oldPass) const
{
	if (!AiProbe::fairFor(_unit->getFaction()) || bu->getFaction() == _unit->getFaction())
	{
		return 1;
	}
	TileEngine *te = _save->getTileEngine();
	if (!escape)
	{
		// the same skip in every state: no ray to the true tile - not taken, whatever the side knows; so the ray is read
		// only where the side may know the place
		if (!te->visible(_unit, bu->getTile()))
		{
			return 0;
		}
		state = AiProbe::fairState(_save, _unit, bu, mem, dir);
		if (state == AiProbe::FAIR_CURRENT || state == AiProbe::FAIR_CHEAT)
		{
			return 1;
		}
		oldPass = 1;
		AiProbe::fairSel(_unit, bu, cons, state, oldPass, 0, "none", mem);
		return 0;
	}
	state = AiProbe::fairState(_save, _unit, bu, mem, dir);
	if (state == AiProbe::FAIR_CURRENT || state == AiProbe::FAIR_CHEAT)
	{
		return 1;
	}
	// diagnostics only: would the old ray have taken it (no AiKnownPlace scope is open, so this reads nothing moved)
	oldPass = AiKnownPlace::any() ? -1 : (te->visible(_unit, bu->getTile()) ? 1 : 0);
	if (state == AiProbe::FAIR_UNKNOWN)
	{
		AiProbe::fairSel(_unit, bu, cons, state, oldPass, 0, "none", mem);
		return 0;
	}
	return 2;
}

/**
 * Selects a point near enough to our target to perform a melee attack.
 * @param target Pointer to a target.
 * @param maxTUs Maximum time units the path to the target can cost.
 * @return True if a point was found.
 */
bool AIModule::selectPointNearTarget_r2(BattleUnit *target, int maxTUs)
{
	Position kp;
	int kdir = 0;
	const int kind = knownPlace(target, "melee", kp, kdir);
	if (kind == 2) return false;
	AiKnownPlace known(_save, target, kind, kp, kdir);
	int size = _unit->getArmor()->getSize();
	int sizeTarget = target->getArmor()->getSize();
	int dirTarget = target->getDirection();
	// Note to self: AI doesn't attack units of the same faction, so we don't need to worry about ignoring melee dodge here
	float dodgeChanceDiff = target->getArmor()->getMeleeDodge(target) * target->getArmor()->getMeleeDodgeBackPenalty() * _attackAction.diff / 160.0f;
	bool returnValue = false;
	int distance = 1000;
	for (int z = -1; z <= 1; ++z)
	{
		for (int x = -size; x <= sizeTarget; ++x)
		{
			for (int y = -size; y <= sizeTarget; ++y)
			{
				if (x || y) // skip the unit itself
				{
					Position checkPath = target->getPosition() + Position (x, y, z);
					if (_save->getTile(checkPath) == 0 || std::find(_reachable.begin(), _reachable.end(), _save->getTileIndex(checkPath))  == _reachable.end())
						continue;
					int dir = _save->getTileEngine()->getDirectionTo(checkPath, target->getPosition());
					bool valid = knownMeleeRange(checkPath, target, kind, kp, kdir);
					bool fitHere = _save->setUnitPosition(_unit, checkPath, true);

					// the determinism hunt (OXCE_AI_TRACE_MELEE, bench builds only): every candidate tile with what decided it
					static const bool trace = AiProbe::param("OXCE_AI_TRACE_MELEE", 0) > 0;
					if (trace && AiProbe::active())
					{
						Log(LOG_INFO) << "[AIMELEE] unit=" << _unit->getId() << " target=" << target->getId() << " tile=" << checkPath
							<< " valid=" << valid << " fit=" << fitHere << " danger=" << _save->getTile(checkPath)->getDangerous()
							<< " dodge=" << dodgeChanceDiff << " maxtu=" << maxTUs;
					}
					if (valid && fitHere && !_save->getTile(checkPath)->getDangerous())
					{
						_save->getPathfinding()->calculate(_unit, checkPath, BAM_NORMAL, 0, maxTUs);

						//for 100% dodge diff and on 4th difficulty it will allow aliens to move 10 squares around to made attack from behind.
						int distanceCurrent = _save->getPathfinding()->getPath().size() - dodgeChanceDiff * _save->getTileEngine()->getArcDirection(dir - 4, dirTarget);
						if (trace && AiProbe::active())
						{
							Log(LOG_INFO) << "[AIMELEE] unit=" << _unit->getId() << " tile=" << checkPath << " path=" << _save->getPathfinding()->getPath().size()
								<< " start=" << _save->getPathfinding()->getStartDirection() << " dist=" << distanceCurrent << " best=" << distance;
						}
						if ((_save->getPathfinding()->getStartDirection() != -1 || _save->getPathfinding()->atDestination()) && distanceCurrent < distance)
						{
							_attackAction.target = checkPath;
							returnValue = true;
							distance = distanceCurrent;
						}
						_save->getPathfinding()->abortPath();
					}
				}
			}
		}
	}
	return returnValue;
}

/**
 * Selects a point near enough to our target to perform a melee attack.
 * Note: Differs from selectPointNearTarget() in that it doesn't consider:
 *  - remaining TUs (charge even if not enough TUs to attack)
 *  - dangerous tiles (grenades? pfff!)
 *  - melee dodge (not intelligent enough to attack from behind)
 * @param target Pointer to a target.
 * @return True if a point was found.
 */
bool AIModule::selectPointNearTargetLeeroy_r2(BattleUnit *target, bool canRun)
{
	Position kp;
	int kdir = 0;
	const int kind = knownPlace(target, "melee", kp, kdir);
	if (kind == 2) return false;
	AiKnownPlace known(_save, target, kind, kp, kdir);
	int size = _unit->getArmor()->getSize();
	int targetsize = target->getArmor()->getSize();
	bool returnValue = false;
	unsigned int distance = 1000;
	for (int z = -1; z <= 1; ++z)
	{
		for (int x = -size; x <= targetsize; ++x)
		{
			for (int y = -size; y <= targetsize; ++y)
			{
				if (x || y) // skip the unit itself
				{
					Position checkPath = target->getPosition() + Position(x, y, z);
					if (_save->getTile(checkPath) == 0)
						continue;
					bool valid = knownMeleeRange(checkPath, target, kind, kp, kdir);
					bool fitHere = _save->setUnitPosition(_unit, checkPath, true);

					if (valid && fitHere)
					{
						_save->getPathfinding()->calculate(_unit, checkPath, canRun ? BAM_RUN : BAM_NORMAL, 0, 100000); // disregard unit's TUs.
						if ((_save->getPathfinding()->getStartDirection() != -1 || _save->getPathfinding()->atDestination()) && _save->getPathfinding()->getPath().size() < distance)
						{
							_attackAction.target = checkPath;
							returnValue = true;
							distance = _save->getPathfinding()->getPath().size();
						}
						_save->getPathfinding()->abortPath();
					}
				}
			}
		}
	}
	return returnValue;
}

/**
 * Selects a target from a list of units seen by spotter units for out-of-LOS actions and populates _attackAction with the relevant data
 * @return True if we have a target selected
 */
bool AIModule::selectSpottedUnitForSniper_r2()
{
	_aggroTarget = 0;
	// 092: the weapon the plan came in with; a failed search hands it back unchanged (nullptr included)
	BattleItem *const planWeapon092 = _attackAction.weapon;

	// Create a list of spotted targets and the type of attack we'd like to use on each
	std::vector<std::pair<BattleUnit*, BattleAction>> spottedTargets;

	// Get the TU costs for each available attack type
	BattleActionCost costAuto(BA_AUTOSHOT, _attackAction.actor, _attackAction.weapon);
	BattleActionCost costSnap(BA_SNAPSHOT, _attackAction.actor, _attackAction.weapon);
	BattleActionCost costAimed(BA_AIMEDSHOT, _attackAction.actor, _attackAction.weapon);

	BattleActionCost costThrow;
	// Only want to check throwing if we have a grenade, the default constructor (line above) conveniently returns false from haveTU()
	if (_grenade)
	{
		// We know we have a grenade, now we need to know if we have the TUs to throw it
		costThrow.type = BA_THROW;
		costThrow.actor = _attackAction.actor;
		costThrow.weapon = _unit->getGrenadeFromBelt(_save);
		costThrow.updateTU();
		costThrow.Time += 4; // Vanilla TUs for AI picking up grenade from belt
		costThrow += _attackAction.actor->getActionTUs(BA_PRIME, costThrow.weapon);
	}

	for (auto* bu : *_save->getUnits())
	{
		if (validTarget(bu, true, true) && bu->getTurnsLeftSpottedForSnipersByFaction(_unit->getFaction()))
		{
			// AI2-H FAIR KNOWLEDGE: the target is scored where the spotters last saw it
			Position kp;
			int kdir = 0;
			const int kind = knownPlace(bu, "sniper", kp, kdir);
			if (kind == 2)
				continue;
			AiKnownPlace known(_save, bu, kind, kp, kdir);
			// Determine which firing mode to use based on how many hits we expect per turn and the unit's intelligence/aggression
			_aggroTarget = bu;
			_attackAction.type = BA_RETHINK;
			_attackAction.target = bu->getPosition();
			extendedFireModeChoice(costAuto, costSnap, costAimed, costThrow, true);

			BattleAction chosenAction = _attackAction;
			if (chosenAction.type == BA_THROW)
				chosenAction.weapon = costThrow.weapon;

			const bool direct = chosenAction.type == BA_AUTOSHOT || chosenAction.type == BA_SNAPSHOT || chosenAction.type == BA_AIMEDSHOT;
			// AI3-FF (bench): OXCE_AI_FF_RISK bit 4 - the line to the place the spotters saw it (projectileAction's rule)
			static const int ffRisk = (int)AiProbe::param("OXCE_AI_FF_RISK", 0);
			const bool ffSec = (ffRisk & 4) && direct && _attackAction.type != BA_RETHINK && ffLineRisk(kind == 1 ? kp : bu->getPosition());
			if (ffSec && _ffSecRec != AiProbe::nextRec())
			{
				_ffSecRec = AiProbe::nextRec();
				AiProbe::note(_unit, "ff.sec.sniper");
			}
			// step 5 G2 (L2S5): no throw at a cell the executor refused from this tile this unit-turn
			const bool g2Skip = foeFix() && chosenAction.type == BA_THROW && throwFailedHere(kind == 1 ? kp : bu->getPosition());
			if (_attackAction.type != BA_RETHINK && !ffSec && !(direct && zeroEffectReject("sniper", chosenAction.type, chosenAction.weapon, bu))
				&& !g2Skip && !sniperAoeEfficacyReject(chosenAction, bu))
			{
				std::pair<BattleUnit*, BattleAction> spottedTarget;
				spottedTarget = std::make_pair(bu, chosenAction);
				spottedTargets.push_back(spottedTarget);
			}
		}
	}

	int numberOfTargets = static_cast<int>(spottedTargets.size());

	if (numberOfTargets) // Now that we have a list of valid targets, pick one and return.
	{
		_probeScore = INT_MIN; // each target was scored, the pick is random
		int pick = RNG::generate(0, numberOfTargets - 1);
		_aggroTarget = spottedTargets.at(pick).first;
		_attackAction.target = knownPos(_aggroTarget, "sniper");
		_attackAction.type = spottedTargets.at(pick).second.type;
		_attackAction.weapon = spottedTargets.at(pick).second.weapon;
	}
	else // We didn't find a suitable target
	{
		// Make sure we reset anything we might have changed while testing for targets
		_aggroTarget = 0;
		_attackAction.type = BA_RETHINK;
		_attackAction.weapon = planWeapon092;
	}

	return _aggroTarget != 0;
}

/**
 * Scores a firing mode for a particular target based on a accuracy / TUs ratio
 * @param action Pointer to the BattleAction determining the firing mode
 * @param target Pointer to the BattleUnit we're trying to target
 * @param checkLOF Set to true if you want to check for a valid line of fire
 * @return The calculated score
 */
int AIModule::scoreFiringMode_r2(BattleAction *action, BattleUnit *target, bool checkLOF)
{
	// Sanity check first, if the passed action has no type or weapon, return 0.
	if (!action->type || !action->weapon)
	{
		return 0;
	}
	auto* weapon = action->weapon->getRules();

	// Get base accuracy for the action
	int accuracy = BattleUnit::getFiringAccuracy(BattleActionAttack::GetBeforeShoot(*action), _save->getMod());
	int distanceSq = _unit->distance3dToUnitSq(target);
	int distance = (int)std::ceil(sqrt(float(distanceSq)));

	{
		int upperLimit, lowerLimit;
		int dropoff = weapon->calculateLimits(upperLimit, lowerLimit, _save->getDepth(), action->type);

		if (distance > upperLimit)
		{
			accuracy -= (distance - upperLimit) * dropoff;
		}
		else if (distance < lowerLimit)
		{
			accuracy -= (lowerLimit - distance) * dropoff;
		}
	}

	bool outOfRange = action->type == BA_THROW
		? weapon->isOutOfThrowRange(distanceSq, _save->getDepth())
		: weapon->isOutOfRange(distanceSq);

	if (outOfRange)
	{
		accuracy = 0;
	}

	int numberOfShots = 1;
	if (action->type == BA_AIMEDSHOT)
	{
		numberOfShots = weapon->getConfigAimed()->shots;
	}
	else if (action->type == BA_SNAPSHOT)
	{
		numberOfShots = weapon->getConfigSnap()->shots;
	}
	else if (action->type == BA_AUTOSHOT)
	{
		numberOfShots = weapon->getConfigAuto()->shots;
	}
	// The burst stops when the loaded ammo runs out (ProjectileFlyBState::think), so only the shots the clip
	// holds now are counted; a weapon feeding itself or with an unlimited clip is not limited
	if (numberOfShots > 1 && action->type != BA_THROW)
	{
		int spendPerShot = 1;
		const BattleItem *ammo = action->weapon->getAmmoForAction(action->type, nullptr, &spendPerShot);
		if (ammo && ammo != action->weapon && ammo->getRules()->getClipSize() > 0 && spendPerShot > 0)
		{
			numberOfShots = std::min(numberOfShots, std::max(1, ammo->getAmmoQuantity() / spendPerShot));
		}
	}

	int tuCost = _unit->getActionTUs(action->type, action->weapon).Time;
	// Need to include TU cost of getting grenade from belt + priming if we're checking throwing
	if (action->type == BA_THROW && _grenade)
	{
		// FIXME: why not just use action->weapon ?
		auto* grenadeItem = _unit->getGrenadeFromBelt(_save);
		tuCost = _unit->getActionTUs(action->type, grenadeItem).Time;
		tuCost += 4;
		tuCost += _unit->getActionTUs(BA_PRIME, grenadeItem).Time;
	}
	int tuTotal = _unit->getBaseStats()->tu;

	// Return a score of zero if this firing mode doesn't exist for this weapon
	if (!tuCost)
	{
		return 0;
	}

	if (checkLOF)
	{
		Position origin = _save->getTileEngine()->getOriginVoxel((*action), 0);
		Position targetPosition;

		if (action->weapon->getArcingShot(action->type) || action->type == BA_THROW)
		{
			targetPosition = target->getPosition().toVoxel() + Position (8,8, (2 + -target->getTile()->getTerrainLevel()));
			if (action->type == BA_THROW)
			{
				// A throw is validated for the execution's own throw point
				targetPosition = plannerThrowVoxel(_save, target->getPosition());
			}
			if (!_save->getTileEngine()->validateThrow((*action), origin, targetPosition, _save->getDepth()))
			{
				return 0;
			}
		}
		else
		{
			AiProbe::HypoTag hypoTag("sniper"); // AI2-G: a real target on its own tile - the call must keep D1 semantics
			if (!_save->getTileEngine()->canTargetUnit(&origin, target->getTile(), &targetPosition, _unit, false, target, foeFix()))
			{
				return 0;
			}
		}
	}

	return accuracy * numberOfShots * tuTotal / tuCost;
}

/**
 * AI3-E (bench, OXCE_AI_FIRE_MODE_EV): what a direct firing mode is expected to do to the target this turn - the engine's
 * accuracy with the range dropoff (as scoreFiringMode, capped to 0..100) as the hit chance, times the shots of the mode, times
 * the damage after the armour's ruleset modifier and the ruleset armour of the side the shot comes from (BattleUnit::damage,
 * by the target's place and facing its side honestly knows), times the uses the unit's current time units allow. Read: the
 * attacker's own weapon, ammo and stats, the target's armour rule, the remembered place; not read: current armour, health.
 * @param why The reason when the mode cannot be modelled (the result is then negative).
 * @return The expected damage, -1 when not modelled.
 */
double AIModule::fireModeEffect_r2(BattleAction *action, BattleUnit *target, const char *&why)
{
	why = "";
	if (action->type != BA_AIMEDSHOT && action->type != BA_SNAPSHOT && action->type != BA_AUTOSHOT)
	{
		why = "not_direct";
		return -1.0;
	}
	const RuleItem *weapon = action->weapon->getRules();
	BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(*action);
	if (!attack.damage_item)
	{
		why = "no_ammo";
		return -1.0;
	}
	const RuleItem *item = attack.damage_item->getRules();
	if (item->getExplosionRadius(attack) != 0)
	{
		why = "area";
		return -1.0;
	}
	const RuleDamageType *dt = item->getDamageType();
	if (!dt)
	{
		why = "no_damage_type";
		return -1.0;
	}

	// the target's side as its side knows it: the remembered place and facing (FAIR_KNOWLEDGE), as AiProbe::fairPlace
	Position tpos = target->getPosition();
	int tdir = target->getDirection();
	if (AiProbe::fairFor(_unit->getFaction()) && target->getFaction() != _unit->getFaction()
		&& !(_unit->getFaction() == FACTION_HOSTILE && _save->isCheating() && target->getFaction() == FACTION_PLAYER))
	{
		Position seen;
		int seenDir = 0;
		if (!target->getAiSeen(_unit->getFaction(), seen, seenDir))
		{
			why = "side_unknown";
			return -1.0;
		}
		tpos = seen;
		tdir = seenDir;
	}

	int accuracy = BattleUnit::getFiringAccuracy(attack, _save->getMod());
	const int distanceSq = _unit->distance3dToPositionSq(tpos);
	const int distance = (int)std::ceil(sqrt(float(distanceSq)));
	{
		int upperLimit, lowerLimit;
		int dropoff = weapon->calculateLimits(upperLimit, lowerLimit, _save->getDepth(), action->type);
		if (distance > upperLimit)
		{
			accuracy -= (distance - upperLimit) * dropoff;
		}
		else if (distance < lowerLimit)
		{
			accuracy -= (lowerLimit - distance) * dropoff;
		}
	}
	if (weapon->isOutOfRange(distanceSq))
	{
		accuracy = 0;
	}
	const double hit = Clamp(accuracy, 0, 100) / 100.0;

	int shots = 1;
	if (action->type == BA_AIMEDSHOT)
		shots = weapon->getConfigAimed()->shots;
	else if (action->type == BA_SNAPSHOT)
		shots = weapon->getConfigSnap()->shots;
	else
		shots = weapon->getConfigAuto()->shots;

	const int tuCost = _unit->getActionTUs(action->type, action->weapon).Time;
	if (tuCost <= 0)
	{
		why = "no_tu_cost";
		return -1.0;
	}
	const int uses = std::max(1, _unit->getTimeUnits() / tuCost);

	// ExplosionBState::init: the power at this range
	int power = 0;
	if (weapon->getIgnoreAmmoPower())
	{
		power += weapon->getPowerBonus(attack);
		power -= weapon->getPowerRangeReduction(distance * 16);
	}
	else
	{
		power += item->getPowerBonus(attack);
		power -= item->getPowerRangeReduction(distance * 16);
	}
	power = std::max(power, 0);

	// BattleUnit::damage: the side of the hit by the direction from the target to the shooter
	const Armor *armor = target->getArmor();
	double sideArmor = armor->getFrontArmor();
	if (!dt->IgnoreDirection)
	{
		const Position rel = (_unit->getPosition() - tpos) * Position(16, 16, 24);
		if (rel.x == 0 && rel.y == 0 && rel.z <= 0)
		{
			sideArmor = armor->getUnderArmor();
		}
		else
		{
			int relativeDirection;
			const int abs_x = abs(rel.x);
			const int abs_y = abs(rel.y);
			if (abs_y > abs_x * 2)
				relativeDirection = 8 + 4 * (rel.y > 0);
			else if (abs_x > abs_y * 2)
				relativeDirection = 10 + 4 * (rel.x < 0);
			else if (rel.x < 0)
				relativeDirection = rel.y > 0 ? 13 : 15;
			else
				relativeDirection = rel.y > 0 ? 11 : 9;
			const double front = armor->getFrontArmor(), right = armor->getRightSideArmor(), rear = armor->getRearArmor(),
				left = armor->getLeftSideArmor();
			switch ((relativeDirection - tdir) % 8)
			{
			case 0: sideArmor = front; break;
			case 1: sideArmor = (2 * front + right) / 3; break;
			case 2: sideArmor = right; break;
			case 3: sideArmor = (2 * rear + right) / 3; break;
			case 4: sideArmor = rear; break;
			case 5: sideArmor = (2 * rear + left) / 3; break;
			case 6: sideArmor = left; break;
			default: sideArmor = (2 * front + left) / 3; break;
			}
		}
	}

	// the expected damage after the resistance modifier and the armour over the roll (two dice: the triangle)
	const float modifier = armor->getDamageModifier(dt->ResistType);
	const float effectiveness = KnowledgeArmor::effectiveness(dt, _unit, action->weapon, attack.damage_item, target, _save);
	const float armorCut = effectiveness > 0.0f ? (float)sideArmor * effectiveness : 0.0f;
	auto afterArmor = [&](int roll)
	{
		int damage = (int)floor(roll * modifier);
		damage -= armorCut;
		return std::max(damage, 0);
	};
	double perHit = 0.0;
	if (dt->RandomType == DRT_UFO_WITH_TWO_DICE)
	{
		const double n = (double)(power + 1) * (power + 1);
		for (int s = 0; s <= 2 * power; ++s)
		{
			perHit += afterArmor(s) * (std::min(s, 2 * power - s) + 1) / n;
		}
	}
	else
	{
		const int lo = dt->getRandomDamage(power, 1);
		const int hi = dt->getRandomDamage(power, 2);
		for (int d = lo; d <= hi; ++d)
		{
			perHit += afterArmor(d);
		}
		perHit /= (hi - lo + 1);
	}
	return hit * shots * perHit * uses;
}

/// The unit a guided launch route ends on - standing, and not of the launcher's own faction.
static bool launchEndUnit(SavedBattleGame *save, BattleUnit *unit, Position end)
{
	Tile *t = save->getTile(end);
	BattleUnit *bu = t ? t->getUnit() : 0;
	return bu && !bu->isOut() && bu->getFaction() != unit->getFaction();
}

/**
 * Selects an AI mode based on a number of factors, some RNG and the results of the rest of the determinations.
 */
void AIModule::evaluateAIMode_r2()
{
	// The attack setupAttack planned, as it stands before the escape evaluation below.
	// setupEscape -> selectNearestTarget(true) -> selectPointNearTarget writes _attackAction.target and _aggroTarget for its own
	// use; a planned attack (not BA_RETHINK) gets both back after each call, the escape action keeps what it computed.
	const Position planTarget = _attackAction.target;
	BattleUnit *const planAggro = _aggroTarget;
	const bool planKeep = _attackAction.type != BA_RETHINK && _attackAction.type != BA_NONE;
	auto restorePlan = [&]()
	{
		if (planKeep && (_attackAction.target != planTarget || _aggroTarget != planAggro))
		{
			_attackAction.target = planTarget;
			_aggroTarget = planAggro;
		}
	};
	if ((_unit->getCharging() && _attackAction.type != BA_RETHINK))
	{
		_AIMode = AI_COMBAT;
		return;
	}
	// don't try to run away as often if we're a melee type, and really don't try to run away if we have a viable melee target, or we still have 50% or more TUs remaining.
	int escapeOdds = 15;
	if (_melee)
	{
		escapeOdds = 12;
	}
	if (_unit->getFaction() == FACTION_HOSTILE && (_unit->getTimeUnits() > _unit->getBaseStats()->tu / 2 || _unit->getCharging()))
	{
		escapeOdds = 5;
	}
	int ambushOdds = 12;
	int combatOdds = 20;
	// we're less likely to patrol if we see enemies.
	int patrolOdds = _visibleEnemies ? 15 : 30;

	// the enemy sees us, we should take retreat into consideration, and forget about patrolling for now.
	if (_spottingEnemies)
	{
		patrolOdds = 0;
		if (_escapeTUs == 0)
		{
			const ProbeMark mark = probeMark('e');
			setupEscape();
			restorePlan();
			probeSlot('e', "escape", mark);
		}
	}

	// melee/blaster units shouldn't consider ambush
	if (!_rifle || _ambushTUs == 0)
	{
		ambushOdds = 0;
		if (_melee)
		{
			combatOdds *= 1.3;
		}
	}

	// if we KNOW there are enemies around...
	if (_knownEnemies)
	{
		if (_knownEnemies == 1)
		{
			combatOdds *= 1.2;
		}

		if (_escapeTUs == 0)
		{
			if (selectClosestKnownEnemy())
			{
				const ProbeMark mark = probeMark('e');
				setupEscape();
				restorePlan();
				probeSlot('e', "escape.known", mark);
			}
			else
			{
				escapeOdds = 0;
			}
		}
	}
	else if (_unit->getFaction() == FACTION_HOSTILE)
	{
		combatOdds = 0;
		escapeOdds = 0;
	}

	// take our current mode into consideration
	switch (_AIMode)
	{
	case AI_PATROL:
		patrolOdds *= 1.1;
		break;
	case AI_AMBUSH:
		ambushOdds *= 1.1;
		break;
	case AI_COMBAT:
		combatOdds *= 1.1;
		break;
	case AI_ESCAPE:
		escapeOdds *= 1.1;
		break;
	}

	// take our overall health into consideration
	if (_unit->getHealth() < _unit->getBaseStats()->health / 3)
	{
		escapeOdds *= 1.7;
		combatOdds *= 0.6;
		ambushOdds *= 0.75;
	}
	else if (_unit->getHealth() < 2 * (_unit->getBaseStats()->health / 3))
	{
		escapeOdds *= 1.4;
		combatOdds *= 0.8;
		ambushOdds *= 0.8;
	}
	else if (_unit->getHealth() < _unit->getBaseStats()->health)
	{
		escapeOdds *= 1.1;
	}

	// take our aggression into consideration
	switch (_unit->getAggression())
	{
	case 0:
		escapeOdds *= 1.4;
		combatOdds *= 0.7;
		break;
	case 1:
		ambushOdds *= 1.1;
		break;
	case 2:
		combatOdds *= 1.4;
		escapeOdds *= 0.7;
		break;
	default:
		combatOdds *= Clamp(1.2 + (_unit->getAggression() / 10.0), 0.1, 2.0);
		escapeOdds *= Clamp(0.9 - (_unit->getAggression() / 10.0), 0.1, 2.0);
		break;
	}

	if (_AIMode == AI_COMBAT)
	{
		ambushOdds *= 1.5;
	}

	// factor in the spotters.
	if (_spottingEnemies)
	{
		escapeOdds = 10 * escapeOdds * (_spottingEnemies + 10) / 100;
		combatOdds = 5 * combatOdds * (_spottingEnemies + 20) / 100;
	}
	else
	{
		escapeOdds /= 2;
	}

	// factor in visible enemies.
	if (_visibleEnemies)
	{
		combatOdds = 10 * combatOdds * (_visibleEnemies + 10) /100;
		if (_closestDist < 5)
		{
			ambushOdds = 0;
		}
	}
	// make sure we have an ambush lined up, or don't even consider it.
	if (_ambushTUs)
	{
		ambushOdds *= 1.7;
	}
	else
	{
		ambushOdds = 0;
	}
	// step 3 B1 (L2S3): after more than AMBUSH_QUIET_MAX quiet turns in ambush the dice give combat, patrol or escape by their weights
	if (foeFix() && _ambushQuiet > AMBUSH_QUIET_MAX && ambushOdds > 0)
	{
		ambushOdds = 0;
	}

	// factor in mission type
	if (_save->getMissionType() == "STR_BASE_DEFENSE")
	{
		escapeOdds *= 0.75;
		ambushOdds *= 0.6;
	}

	// no weapons, not psychic? don't pick combat or ambush
	if (!_melee && !_rifle && !_blaster && !_grenade && _unit->getBaseStats()->psiSkill == 0)
	{
		combatOdds = 0;
		ambushOdds = 0;
	}
	// generate a random number to represent our decision.
	int decision = RNG::generate(1, std::max(1, patrolOdds + ambushOdds + escapeOdds + combatOdds));

	if (decision > escapeOdds)
	{
		if (decision > escapeOdds + ambushOdds)
		{
			if (decision > escapeOdds + ambushOdds + combatOdds)
			{
				_AIMode = AI_PATROL;
			}
			else
			{
				_AIMode = AI_COMBAT;
			}
		}
		else
		{
			_AIMode = AI_AMBUSH;
		}
	}
	else
	{
		_AIMode = AI_ESCAPE;
	}

	// if the aliens are cheating, or the unit is charging, enforce combat as a priority.
	if ((_unit->getFaction() == FACTION_HOSTILE && _save->isCheating()) || _unit->getCharging() != 0)
	{
		_AIMode = AI_COMBAT;
	}
	AiProbe::modeOdds(_unit, patrolOdds, ambushOdds, combatOdds, escapeOdds, decision, _AIMode);


	// enforce the validity of our decision, and try fallback behaviour according to priority.
	if (_AIMode == AI_COMBAT)
	{
		// step 2 A5 (L2S2): the enemy keeps the fire point this think found for its target - the walk's tile has no unit on it,
		// so the code below would pick a random target and search again
		if (foeFix() && _attackAction.type == BA_WALK && _firepointChosen && _aggroTarget && !_unit->getCharging())
		{
			return;
		}
		auto* xtile = _save->getTile(_attackAction.target);
		bool throwingGrenadeOrProxy = _attackAction.type == BA_THROW && _attackAction.weapon && _attackAction.weapon->getRules()->isGrenadeOrProxy();
		// A guided launch aims at its first waypoint, a tile with no unit on it
		// the whole contract of the plan is read, as the executor (ProjectileFlyBState) will use it: the route, its first point
		// as the action's target, its last point on the target unit, the ammo, the number of points, the cost
		bool launchPlanned = false;
		if (_attackAction.type == BA_LAUNCH)
		{
			BattleItem *lw = _attackAction.weapon;
			int maxWp = lw ? lw->getCurrentWaypoints() : 0;
			if (maxWp == -1)
			{
				maxWp = 6 + (_attackAction.diff * 2);
			}
			// the target is read from the route's last point, not from _aggroTarget: selectNearestTarget() (called by setupAttack
			// right after wayPointAction, and again by setupEscape) clears or replaces _aggroTarget, the route keeps its end
			if (!AiProbe::fairKnowledge() && AiProbe::fairFor(_unit->getFaction()) && !_attackAction.waypoints.empty()
				&& !launchEndUnit(_save, _unit, _attackAction.waypoints.back()))
			{
			}
			const bool bad = _attackAction.waypoints.empty()
				|| !lw || !lw->getAmmoForAction(BA_LAUNCH)
				|| (!AiProbe::fairFor(_unit->getFaction()) && !launchEndUnit(_save, _unit, _attackAction.waypoints.back()))
				|| (int)_attackAction.waypoints.size() > maxWp
				|| !BattleActionCost(BA_LAUNCH, _unit, lw).haveTU();
			if (!bad)
			{
				if (_attackAction.target != _attackAction.waypoints.front())
				{
					_attackAction.target = _attackAction.waypoints.front();
					xtile = _save->getTile(_attackAction.target);
				}
				launchPlanned = true;
			}
		}
		if (xtile && (xtile->getUnit() || throwingGrenadeOrProxy || launchPlanned)) // https://openxcom.org/forum/index.php?topic=12145.0
		{
			if (_attackAction.type != BA_RETHINK)
			{
				return;
			}
			const ProbeMark mark = probeMark('x');
			const bool found = findFirePoint_r2();
			probeSlot('x', "firepoint.fallback", mark);
			if (found)
			{
				return;
			}
		}
		else
		{
			const bool picked = selectRandomTarget();
			const ProbeMark mark = probeMark('x');
			BattleUnit *const chosen = _aggroTarget;
			const BattleAction beforeSearch = _attackAction;
			bool found = picked && findFirePoint_r2(chosen);
			// L1 (067): no point for the chosen target - once the old search for the closest one, from the state before the
			// failed search (it changed the plan's fields and the target); none when the closest is the chosen one (the failed
			// search is then the old one, its state stays as it left it). Patrol only if both fail
			if (picked && !found)
			{
				BattleUnit *const failedTarget = _aggroTarget;
				if (selectClosestKnownEnemy() && _aggroTarget != chosen)
				{
					_attackAction = beforeSearch;
					_aggroTarget = chosen;
					found = findFirePoint_r2();
				}
				else
				{
					_aggroTarget = failedTarget;
				}
			}
			probeSlot('x', "firepoint.random", mark);
			if (found)
			{
				return;
			}
		}
		_AIMode = AI_PATROL;
	}

	if (_AIMode == AI_PATROL)
	{
		if (_toNode || _foundBaseModuleToDestroy)
		{
			return;
		}
		// base defense mission protocol: patrol action becomes an attack action when base modules are sighted
		if (_patrolAction.type == BA_SNAPSHOT)
		{
			return;
		}
		_AIMode = AI_AMBUSH;
	}

	if (_AIMode == AI_AMBUSH)
	{
		if (_ambushTUs != 0)
		{
			return;
		}
		_AIMode = AI_ESCAPE;
	}
}

/**
 * Find a position where we can see our target, and move there.
 * check the 11x11 grid for a position nearby where we can potentially target him.
 * @param keep The target already chosen by the caller (selectRandomTarget); null - the closest known one, as before.
 * @return True if a possible position was found.
 */
bool AIModule::findFirePoint_r2(BattleUnit *keep)
{
	// L1 (067 / A-060): the target the caller chose stays the one the search is made for; it passes the same contract it
	// was chosen by (validTarget with civilians, and the side's knowledge of its place below). No new RNG call.
	if (keep && validTarget(keep, true, true))
		_aggroTarget = keep;
	else if (!selectClosestKnownEnemy())
		return false;
	// AI2-H FAIR KNOWLEDGE: the whole search (lines to the target, its view sector, the distance, the final facing) runs with
	// the target where this side knows it to be; no change unless that is not its current place
	Position fkPos;
	int fkDir = 0;
	const int fkKind = knownPlace(_aggroTarget, "firepoint", fkPos, fkDir);
	if (fkKind == 2)
		return false;
	// AI2-H5 MELEE FIREPOINT APPROACH (bench): a unit whose only usable attack is a melee blow treats the target as out of
	// attack range while it cannot strike it from where it stands (where the side knows the target to be), so the approach
	// bonus below applies to it as to a weapon out of range. Psi, grenades, any firearm (blaster included) - not melee-only.
	bool meleeApproach = false;
	// step 4 D2 (L2S4): the enemy's melee-only unit approaches so too, and its point is the best of the window (below: no quit on
	// FAST_PASS_THRESHOLD) - the score grows as the point nears the target, so the first point over it was any near one
	const bool mfaBench = AiProbe::meleeFirepointApproach();
	if (mfaBench || foeFix())
	{
		BattleItem *meleeW = _unit->getUtilityWeapon(BT_MELEE);
		const bool pure = _melee && meleeW && BattleActionCost(BA_HIT, _unit, meleeW).Time > 0
			&& !_rifle && !_blaster && !_grenade
			&& !_unit->getUtilityWeapon(BT_FIREARM) && !_unit->getUtilityWeapon(BT_PSIAMP)
			&& !_unit->getUtilityWeapon(BT_GRENADE) && !_unit->getUtilityWeapon(BT_PROXIMITYGRENADE);
		const bool adj = pure && knownMeleeRange(_unit->getPosition(), _aggroTarget, fkKind, fkPos, fkDir);
		meleeApproach = pure && !adj;
		if (mfaBench && AiProbe::active()) // the bench's line; the player's AI3 (BetterAI) does not write it
		{
			Log(LOG_INFO) << "[AITRACE] {\"ai2h5\":\"mfa\",\"rec\":" << AiProbe::nextRec() << ",\"turn\":" << _save->getTurn()
				<< ",\"unit\":" << _unit->getId() << ",\"target\":" << _aggroTarget->getId() << ",\"kind\":" << fkKind
				<< ",\"pure\":" << (pure ? 1 : 0) << ",\"adj\":" << (adj ? 1 : 0)
				<< ",\"d\":" << Position::distance2d(_unit->getPosition(), fkKind == 1 ? fkPos : _aggroTarget->getPosition()) << "}";
		}
	}
	// step 4 D2 (L2S4): the enemy's approach of a melee-only unit; the point the threshold would have stopped the search at
	const bool d2 = !mfaBench && foeFix() && meleeApproach;
	Position d2Old(-1, -1, -1);
	AiKnownPlace fkKnown(_save, _aggroTarget, fkKind, fkPos, fkDir);
	BattleUnit *fkUnit = fkKnown.on() ? _aggroTarget : nullptr;
	// AI2-A (mode 3): no fire point is sought for a target every direct shot mode of this weapon is proven useless against
	if (zeroEffectMode() >= 1 && _attackAction.weapon)
	{
		int modes = 0, zero = 0, unk = 0, hzero = 0;
		std::string terms;
		for (BattleActionType t : { BA_AIMEDSHOT, BA_SNAPSHOT, BA_AUTOSHOT })
		{
			BattleActionCost c(t, _unit, _attackAction.weapon);
			if (!c.Time)
			{
				continue;
			}
			++modes;
			std::string one;
			const int v1 = zeroEffectVerdict(_save, _unit, t, _attackAction.weapon, _aggroTarget, &one);
			if (zeroHonestMode() >= 1 && zeroHonestLast == AIZ_ZERO)
			{
				++hzero;
			}
			if (v1 == AIZ_ZERO)
			{
				++zero;
			}
			else if (v1 == AIZ_UNKNOWN)
			{
				++unk;
			}
			if (terms.empty())
			{
				terms = one;
			}
		}
		if (modes > 0)
		{
			const bool reject = zeroEffectMode() >= 3 && zero == modes;
			if (AiProbe::active()) // the bench's line; the player's AI3 (BetterAI) does not write it
			{
				Log(LOG_INFO) << "[AITRACE] {\"ai2a\":\"firepoint\",\"rec\":" << AiProbe::nextRec() << ",\"turn\":" << _save->getTurn()
					<< ",\"unit\":" << _unit->getId() << ",\"side\":" << (int)_unit->getFaction() << ",\"target\":" << _aggroTarget->getId()
					<< ",\"modes\":" << modes << ",\"zero\":" << zero << ",\"unk\":" << unk << ",\"tu\":" << _unit->getTimeUnits()
					<< ",\"v\":" << (zero == modes ? (int)AIZ_ZERO : (int)AIZ_POTENTIAL) << ",\"rej\":" << (reject ? 1 : 0) << terms
					<< (zeroHonestMode() >= 1 ? ",\"hzero\":" + std::to_string(hzero) : std::string()) << "}";
			}
			if (reject)
			{
				// AI2-A2: the same outcome as a search that found no point (below), without the search and its shuffle
				_attackAction.type = BA_RETHINK;
				return false;
			}
		}
	}
	// KNOWN_OCCUPANT_PATH_V2 (bench): the target it aims at blocks its own tile for the searches to the points below
	bool ko2Old = false;
	const BattleUnit *ko2 = knownOccupantV2(ko2Old);
	if (AiProbe::knownOccupantPathV2() && _unit->getFaction() == FACTION_HOSTILE)
	{
		_ko2FpRan = true;
		_ko2FpTarget = ko2;
		_ko2FpOld = ko2Old;
	}
	std::vector<Position> randomTileSearch = _save->getTileSearch(); // copy!
	// BEST_CELL (bench): LEVELS - the window on the levels below and above too; FP_BEST - no quit on the threshold;
	// REACHCOST - the score from findReachable's cost, the A* only for a cell that would become the best
	const int cellBits = bestCellBits();
	if (cellBits & AiProbe::BC_LEVELS)
	{
		const size_t flat = randomTileSearch.size();
		for (int dz : { -1, 1 })
		{
			for (size_t i = 0; i < flat; ++i)
			{
				randomTileSearch.push_back(randomTileSearch[i] + Position(0, 0, dz));
			}
		}
	}
	const bool fpBest = (cellBits & AiProbe::BC_FP_BEST) != 0;
	RNG::shuffle(randomTileSearch);
	Position target;
	const int BASE_SYSTEMATIC_SUCCESS = 100;
	const int FAST_PASS_THRESHOLD = 125;
	bool waitIfOutsideWeaponRange = _unit->getGeoscapeSoldier() ? false : _unit->getUnitRules()->waitIfOutsideWeaponRange();
	bool extendedFireModeChoiceEnabled = _save->getMod()->getAIExtendedFireModeChoice();
	int bestScore = 0;
	int droppedByEnergy = 0, overByTu = 0;
	// FIREPOINT_BLOCKED_UNIT_STALL (bench): points by the first step that met a unit, from where it stood, while nothing
	// it may know has changed; the first step of the point chosen instead (same_first_step must stay 0)
	const bool suppress = _fpBlocked && firepointBlockedHolds();
	bool suppressedHere = false;
	int bestDir = -1;
	// FIREPOINT_TARGET_CELL_V1 (bench): not the tile the target stands on - the path there is open only because the target was
	// not spotted this turn (Pathfinding::isBlocked), and the walk stops on it; the target's tile is the one it already aims at
	const bool skipTargetCell = AiProbe::firepointTargetCell();
	bool targetCellRejected = false;
	Position targetCell;
	// step 2 A3 (L2S2): for the enemy with a firearm a candidate tile is judged as the shot from it will be - the weapon's range
	// from there, the sight of a target it sees now (its range at the target tile's light), the line from the origin the shot
	// takes (getOriginVoxel of that tile, standing), the time units of the walk + standing up + its cheapest shot
	BattleItem *a3w = _attackAction.weapon;
	const bool a3 = foeFix() && a3w && a3w->getRules()->getBattleType() == BT_FIREARM && a3w->getCurrentWaypoints() == 0;
	const Position a3At = fkKind == 1 ? fkPos : _aggroTarget->getPosition();
	const bool a3Seen = a3 && _unit->hasVisibleUnit(_aggroTarget) && _aggroTarget->getTile();
	const int a3Stand = _unit->isKneeled() ? _unit->getKneelUpCost() : 0;
	int a3Shot = 0;
	if (a3)
	{
		for (BattleActionType t : { BA_SNAPSHOT, BA_AUTOSHOT, BA_AIMEDSHOT })
		{
			const int c = BattleActionCost(t, _unit, a3w).Time;
			if (c > 0 && a3w->haveAmmoForActionNow(t) && (a3Shot == 0 || c < a3Shot))
				a3Shot = c;
		}
	}
	const int a3Sight = a3Seen ? sightVoxels(_unit, _aggroTarget, _aggroTarget->getTile()->getShade()) : 0;
	_attackAction.type = BA_RETHINK;
	AiProbe::hypoBegin(_unit, "firepoint", _spottingEnemies);
	// CELL_PROF (bench, passive): the loop's time, the cells it scored and where it quit; the shadow search after it
	const bool cellProf = AiProbe::cellProf();
	std::vector<std::pair<int, int>> cellReal;
	int cellIdx = -1, cellBreak = -1;
	const auto cellT0 = cellProf ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
	for (const auto& randomPosition : randomTileSearch)
	{
		++cellIdx;
		Position pos = _unit->getPosition() + randomPosition;
		Tile *tile = _save->getTile(pos);
		if (tile == 0  ||
			std::find(_reachableWithAttack.begin(), _reachableWithAttack.end(), _save->getTileIndex(pos))  == _reachableWithAttack.end())
			continue;
		// A tile inside a blast expected this turn is no fire point - the same
		// rule the ambush, the escape and the approach to a target already have. Read only, no RNG.
		if (tile->getDangerous())
		{
			continue;
		}
		if (a3)
		{
			// the weapon's range from this tile (BattleUnit::distance3dToPositionSq, from here)
			int dx = pos.x - a3At.x, dy = pos.y - a3At.y;
			const int dz = pos.z - a3At.z;
			if (_unit->isBigUnit())
			{
				if (pos.x < a3At.x) dx++;
				if (pos.y < a3At.y) dy++;
			}
			if (a3w->getRules()->isOutOfRange(dx * dx + dy * dy + dz * dz))
			{
				continue;
			}
			// a target this unit sees now - still within its sight from here
			if (a3Seen)
			{
				const long long vx = (long long)(pos.x - a3At.x) * Position::TileXY, vy = (long long)(pos.y - a3At.y) * Position::TileXY;
				const long long vz = (long long)(pos.z - a3At.z) * Position::TileZ;
				if (vx * vx + vy * vy + vz * vz > (long long)a3Sight * a3Sight)
				{
					continue;
				}
			}
		}
		if (skipTargetCell)
		{
			bool onTarget = false;
			const int size = _unit->getArmor()->getSize();
			for (int x = 0; x < size && !onTarget; ++x)
			{
				for (int y = 0; y < size && !onTarget; ++y)
				{
					const Tile *part = _save->getTile(pos + Position(x, y, 0));
					onTarget = part && part->getUnit() == _aggroTarget;
				}
			}
			if (onTarget)
			{
				targetCellRejected = true;
				targetCell = pos;
				continue;
			}
		}
		int score = 0;
		// i should really make a function for this
		Position origin = pos.toVoxel() +
			// 4 because -2 is eyes and 2 below that is the rifle (or at least that's my understanding)
			Position(8,8, _unit->getHeight() + _unit->getFloatHeight() - tile->getTerrainLevel() - 4);
		if (a3)
		{
			// the origin the shot from this tile takes; the walk stands a kneeling unit up
			BattleAction probe;
			probe.actor = _unit;
			probe.type = BA_SNAPSHOT;
			probe.weapon = a3w;
			probe.target = a3At;
			origin = _save->getTileEngine()->getOriginVoxel(probe, tile);
			if (_unit->isKneeled())
				origin.z += _unit->getStandHeight() - _unit->getKneelHeight();
		}

		if (_save->getTileEngine()->canTargetUnit(&origin, _aggroTarget->getTile(), &target, _unit, false, fkUnit, foeFix()))
		{
			// BEST_CELL REACHCOST (bench): scored by findReachable's cost first; a cell that cannot beat the best so far
			// needs no path search (it would not be taken whatever the path)
			const int reach = reachCostAt(pos);
			int pre = INT_MIN;
			if (reach >= 0)
			{
				pre = firePointTerms(pos, reach, meleeApproach);
				if (pre <= bestScore)
					continue;
			}
			calculateKnownOccupantV2(pos, ko2, _ko2FpHits);
			// can move here
			if (_save->getPathfinding()->getStartDirection() != -1)
			{
				// FIREPOINT_ENERGY_PATH_V1 (bench): the walk goes by this path, not by the one findReachable found the tile by
				const int over = AiProbe::firepointPathOver(_save, _unit, _reachableTuMax, _reachableEnergyMax);
				overByTu += (over & 2) ? 1 : 0;
				if (over & 1)
				{
					++droppedByEnergy;
					continue;
				}
				if (a3 && a3Shot > 0)
				{
					// step 2 A3 (L2S2): the walk, standing up and the cheapest shot fit in the time units it has now
					const int walkTu = reach >= 0 ? reach : _save->getPathfinding()->getTotalTUCost();
					if (walkTu + a3Stand + a3Shot > _unit->getTimeUnits())
					{
						continue;
					}
				}
				if (suppress && _save->getPathfinding()->getStartDirection() == _fpBlockedDir)
				{
					// any point by the step that met the unit, not only the point it was walking to: another point by the
					// same step meets it again (the observation seed 1458 - 81 such reselections with the point in the key)
					if (!suppressedHere)
					{
						AiProbe::tally(_unit, "fpblocked.suppressed");
					}
					suppressedHere = true;
					_fpSuppressedNow = true;
					continue;
				}
				if (pre != INT_MIN)
				{
					score = pre; // BEST_CELL REACHCOST: the same terms by findReachable's cost
				}
				else
				{
				score = BASE_SYSTEMATIC_SUCCESS - getSpottingUnits(pos) * 10;
				score += _unit->getTimeUnits() - _save->getPathfinding()->getTotalTUCost();
				if (!_aggroTarget->checkViewSector(pos))
				{
					score += 10;
				}
				AiProbe::hypoPre(pos, score);

				// Extended behavior: if we have a limited-range weapon, bump up the score for getting closer to the target, down for further
				if (!waitIfOutsideWeaponRange && extendedFireModeChoiceEnabled)
				{
					int distanceToTargetSq = _unit->distance3dToUnitSq(_aggroTarget);
					int distanceToTarget = (int)std::ceil(sqrt(float(distanceToTargetSq)));
					if ((_attackAction.weapon && _attackAction.weapon->getRules()->isOutOfRange(distanceToTargetSq)) || meleeApproach) // make sure we can get the ruleset before checking the range
					{
						int proposedDistance = Position::distance2d(pos, _aggroTarget->getPosition());
						proposedDistance = std::max(proposedDistance, 1);
						AiProbe::hypoScale(pos, distanceToTarget, proposedDistance);
						score = score * distanceToTarget / proposedDistance;
					}
				}
				}

				AiProbe::traceTile(_unit, "firepoint", pos, score);
				if (cellProf)
				{
					cellReal.emplace_back(_save->getTileIndex(pos), score);
				}
				if (score > bestScore)
				{
					bestScore = score;
					bestDir = _save->getPathfinding()->getStartDirection();
					_attackAction.target = pos;
					_attackAction.finalFacing = _save->getTileEngine()->getDirectionTo(pos, _aggroTarget->getPosition());
					if (score > FAST_PASS_THRESHOLD && !fpBest)
					{
						if (d2)
						{
							if (d2Old.x == -1)
								d2Old = pos; // step 4 D2 (L2S4): the old rule stopped here; the search goes on
						}
						else
						{
							cellBreak = cellIdx;
							break;
						}
					}
				}
			}
		}
	}
	if (cellProf)
	{
		AiProbe::CellStat s;
		s.ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - cellT0).count();
		s.threshold = FAST_PASS_THRESHOLD;
		s.scanned = (int)cellReal.size();
		for (const auto &c : cellReal) s.passed += c.second > FAST_PASS_THRESHOLD ? 1 : 0;
		s.breakAt = cellBreak;
		s.chosen = bestScore > 0 ? bestScore : INT_MIN;
		CellCtx c;
		c.fkUnit = fkUnit;
		c.meleeApproach = meleeApproach;
		c.skipDir = suppress ? _fpBlockedDir : -1;
		c.skipTargetCell = skipTargetCell;
		c.ko2 = ko2;
		cellShadow(s, cellReal, false, c);
		// why no line: the centre line from the unit's own cell (the loop's origin) to the target's middle - no random numbers
		Tile *fromTile = _save->getTile(_unit->getPosition());
		Tile *targetTile = _aggroTarget->getTile();
		if (fromTile && targetTile)
		{
			s.dist = (int)std::ceil(std::sqrt((float)_unit->distance3dToUnitSq(_aggroTarget)));
			s.dz = targetTile->getPosition().z - _unit->getPosition().z;
			s.seen = _unit->hasVisibleUnit(_aggroTarget) ? 1 : 0;
			const Position from = _unit->getPosition().toVoxel() +
				Position(8, 8, _unit->getHeight() + _unit->getFloatHeight() - fromTile->getTerrainLevel() - 4);
			const Position to = targetTile->getPosition().toVoxel() +
				Position(8, 8, _aggroTarget->getFloatHeight() - targetTile->getTerrainLevel() + _aggroTarget->getHeight() / 2);
			std::vector<Position> hit;
			const VoxelType v = _save->getTileEngine()->calculateLineVoxel(from, to, false, &hit, _unit);
			s.blk = (int)v;
			if (v != V_EMPTY && !hit.empty())
			{
				const Position at = hit.back().toTile();
				Tile *hitTile = _save->getTile(at);
				s.blkDist = Position::distance2d(_unit->getPosition(), at);
				if (v == V_UNIT && hitTile && hitTile->getUnit() == _aggroTarget)
				{
					s.blk = 6;
				}
				else if (hitTile && v >= V_FLOOR && v <= V_OBJECT && hitTile->getMapData((TilePart)v))
				{
					s.blkArmor = hitTile->getMapData((TilePart)v)->getArmor();
				}
			}
			// what the weapon in hand does to that part: power as ExplosionBState::init at the obstacle's range, the tile
			// damage of one hit at the top of its rolls (TileDamageMethod 1: 3/2 power; detonate: the power itself)
			if (_attackAction.weapon)
			{
				const BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(BattleActionCost(BA_SNAPSHOT, _unit, _attackAction.weapon));
				if (attack.damage_item && attack.damage_item->getRules()->getDamageType())
				{
					const RuleItem *weapon = _attackAction.weapon->getRules();
					const RuleItem *item = attack.damage_item->getRules();
					const RuleDamageType *dt = item->getDamageType();
					const int range = std::max(s.blkDist, 0) * 16;
					int power = weapon->getIgnoreAmmoPower()
						? weapon->getPowerBonus(attack) - weapon->getPowerRangeReduction(range)
						: item->getPowerBonus(attack) - item->getPowerRangeReduction(range);
					power = std::max(power, 0);
					s.power = power;
					s.method = dt->TileDamageMethod;
					s.toTile = (int)std::round(dt->ToTile * 100);
					s.rad = item->getExplosionRadius(attack);
					const int raw = s.rad != 0 ? power : dt->TileDamageMethod == 1 ? 3 * power / 2 : power;
					const int d = (int)std::round(raw * dt->ToTile);
					s.maxTile = dt->TileDamageLimit >= 0 && d > dt->TileDamageLimit ? dt->TileDamageLimit : d;
				}
			}
			for (const BattleItem *it : *_unit->getInventory())
			{
				const BattleType bt = it->getRules()->getBattleType();
				if (bt == BT_GRENADE || bt == BT_PROXIMITYGRENADE)
				{
					s.gren = 1;
					break;
				}
			}
		}
		AiProbe::cellSearch(_save, _unit, "fp", s);
	}
	AiProbe::hypoEnd(_unit, "firepoint", bestScore > 70, _attackAction.target, bestScore);
	if (droppedByEnergy || overByTu)
	{
		AiProbe::firepointDropped(_unit, droppedByEnergy, overByTu);
	}
	if (targetCellRejected)
	{
		AiProbe::firepointTargetCellRejected(_unit, targetCell, bestScore > 70, _attackAction.target);
	}

	if (bestScore > 70)
	{
		_probeScore = bestScore;
		_attackAction.type = BA_WALK;
		_firepointChosen = true;
		_firepointChosenAt = _attackAction.target;
		_ko2FpChosenTarget = ko2;
		if (suppressedHere && bestDir == _fpBlockedDir)
		{
			AiProbe::tally(_unit, "fpblocked.same_first_step");
		}
		if (_traceAI)
		{
			Log(LOG_INFO) << "Firepoint found at " << _attackAction.target << ", with a score of: " << bestScore;
		}
		return true;
	}
	if (_traceAI)
	{
		Log(LOG_INFO) << "Firepoint failed, best estimation was: " << _attackAction.target << ", with a score of: " << bestScore;
	}

	return false;
}

/**
 * Decides if it worth our while to create an explosion here.
 * Return value in same range as number affected targets but not equal exactly to that value.
 * @param targetPos The target's position.
 * @param attackingUnit The attacking unit.
 * @param radius How big the explosion will be.
 * @param diff Game difficulty.
 * @param grenade Is the explosion coming from a grenade?
 * @return Value greater than zero if it is worthwhile creating an explosion in the target position. Bigger value better target.
 */
int AIModule::explosiveEfficacy_r2(Position targetPos, BattleUnit *attackingUnit, int radius, int diff, bool grenade) const
{
	Tile *targetTile = _save->getTile(targetPos);
	// AI2-B2: the terms of this call, read only
	const bool probe = AiProbe::blastProbe();
	AiProbe::EffNote note;
	auto done = [&](int result, const char *path)
	{
		if (probe)
		{
			note.unit = attackingUnit->getId();
			note.x = targetPos.x;
			note.y = targetPos.y;
			note.z = targetPos.z;
			note.radius = radius;
			note.grenade = grenade;
			note.targetFaction = (int)_targetFaction;
			note.result = result;
			note.path = path;
			AiProbe::effDone(note);
		}
		return result;
	};

	// don't throw grenades at flying enemies.
	if (grenade && targetPos.z > 0 && targetTile->hasNoFloor(_save))
	{
		return done(false, "fly");
	}

	if (diff == -1)
	{
		diff = _save->getBattleState()->getGame()->getSavedGame()->getDifficultyCoefficient();
	}
	int distance = Position::distance2d(attackingUnit->getPosition(), targetPos);
	int injurylevel = attackingUnit->getBaseStats()->health - attackingUnit->getHealth();
	int desperation = (100 - attackingUnit->getMorale()) / 10;
	int enemiesAffected = 0;
	// if we're below 1/3 health, let's assume things are dire, and increase desperation.
	if (injurylevel > (attackingUnit->getBaseStats()->health / 3) * 2)
		desperation += 3;

	int efficacy = AIW_SCALE * desperation;
	// AI3-FF (bench): OXCE_AI_FF_RISK bit 1 - a blast that reaches our own side (or the thrower) is judged by the weights of
	// the units it reaches alone: desperation and difficulty add to efficacy but cannot buy the trade of ours for theirs.
	// A blast on enemies with none of ours in it is not touched. No RNG.
	static const int ffRisk = (int)AiProbe::param("OXCE_AI_FF_RISK", 0);
	const bool ffTrade = (ffRisk & 1) != 0;
	int ffUnits = 0;
	bool ffOwn = false;
	if (probe)
	{
		note.diff = diff;
		note.desp = desperation;
		note.hurt = injurylevel > (attackingUnit->getBaseStats()->health / 3) * 2;
	}

	// don't go kamikaze unless we're already doomed.
	if (abs(attackingUnit->getPosition().z - targetPos.z) <= Options::battleExplosionHeight && distance <= radius)
	{
		efficacy -= AIW_SCALE * 4;
		ffUnits -= AIW_SCALE * 4;
		ffOwn = true;
		if (probe)
		{
			note.kamikaze = true;
			note.units.push_back({ attackingUnit->getId(), (int)attackingUnit->getFaction(), 0, 6 });
		}
	}

	// allow difficulty to have its influence
	// AI2-B2a V1: OXCE_AI_EFFICACY_NO_DIFF=1 drops only the POSITIVE part of this term (min(0, term)): difficulty 2-4 lose
	// their bonus, the penalty of difficulty 0 and the -50 of reaction fire (diff -1, TileEngine::tryReaction) stay.
	// Desperation, kamikaze and the unit weights stay as they are, and diff keeps its other uses (waypoints, victim choice
	// odds, dodge). No RNG here.
	static const bool noDiff = AiProbe::param("OXCE_AI_EFFICACY_NO_DIFF", 0) != 0;
	const int diffTerm = AIW_SCALE * diff/2;
	if (!noDiff)
	{
		efficacy += diffTerm;
	}
	else
	{
		efficacy += std::min(0, diffTerm);
		if (probe)
		{
			note.noDiff = true;
		}
	}

	// account for the unit we're targetting
	// AI2-H FAIR KNOWLEDGE: the units count where this side knows them to be - the one on the target tile and those around it
	const bool fair = AiProbe::fairFor(_unit->getFaction());
	BattleUnit *target = fair ? fairOccupant(targetPos) : targetTile->getUnit();
	// A reached body is told by the unit on the tile the line stopped at (large units have four
	// tiles, the line seldom ends on the corner one); one of ours on a tile grenaded this turn is still a loss;
	// only a unit of the faction we fight is counted as an enemy affected. Weights and thresholds are not touched. No RNG.
	if (target && getTargetAttackWeight(target) < 0)
	{
		// AI3-FF (bench) bit 1: one of ours on the target tile is no enemy, and a grenaded tile does not shield it
		efficacy += getTargetAttackWeight(target);
		ffUnits += getTargetAttackWeight(target);
		ffOwn = true;
		if (probe)
			note.units.push_back({ target->getId(), (int)target->getFaction(), (int)getTargetAttackWeight(target), 4 });
	}
	else if (target && !targetTile->getDangerous())
	{
		if (target->getFaction() == _targetFaction)
		{
			++enemiesAffected;
		}
		efficacy += getTargetAttackWeight(target);
		ffUnits += getTargetAttackWeight(target);
		if (probe)
			note.units.push_back({ target->getId(), (int)target->getFaction(), (int)getTargetAttackWeight(target), 4 });
	}
	else if (probe && target)
	{
		note.units.push_back({ target->getId(), (int)target->getFaction(), (int)getTargetAttackWeight(target), 5 });
	}

	for (auto* bu : *_save->getUnits())
	{
		Position bpos = bu->getPosition();
		if (fair && !bu->isOut() && bu != attackingUnit && bu != target)
		{
			Position kp;
			int kdir = 0;
			const int kind = knownPlace(bu, "blast", kp, kdir);
			if (kind == 2)
			{
				continue;
			}
			if (kind == 1)
			{
				bpos = kp;
			}
		}
		// the body is not where it is counted: moved since seen, or set at the known place by a caller's scope
		const bool hypo = fair && (bpos != bu->getPosition() || _save->getTile(bpos)->getUnit() != bu);
			// don't grenade dead guys
		if (!bu->isOut() &&
			// don't count ourself twice
			bu != attackingUnit &&
			// don't count the target twice
			bu != target &&
			// don't count units that probably won't be affected cause they're out of range
			abs(bpos.z - targetPos.z) <= Options::battleExplosionHeight &&
			Position::distance2d(bpos, targetPos) <= radius)
		{
			if ((bpos == bu->getPosition() ? bu->getTile() : _save->getTile(bpos))->getDangerous()
				// AI3-FF (bench) bit 1: one of ours on a grenaded tile is still hit
				&& getTargetAttackWeight(bu) >= 0)
			{
				// don't count people who were already grenaded this turn
				if (probe)
					note.units.push_back({ bu->getId(), (int)bu->getFaction(), (int)getTargetAttackWeight(bu), 2 });
				continue;
			}

			auto weight = getTargetAttackWeight(bu);

			if (weight == 0)
			{
				// AI do not know anything about this unit
				if (probe)
					note.units.push_back({ bu->getId(), (int)bu->getFaction(), 0, 3 });
				continue;
			}

			// trace a line from the grenade origin to the unit we're checking against
			Position voxelPosA = Position (targetPos.toVoxel() + TileEngine::voxelTileCenter);
			Position voxelPosB = Position (bpos.toVoxel() + TileEngine::voxelTileCenter);
			std::vector<Position> traj;
			int collidesWith = _save->getTileEngine()->calculateLineVoxel(voxelPosA, voxelPosB, false, &traj, target, bu);

			// a body that is not there is reached when the line comes to its place unhit
			bool blastBody = false;
			if (collidesWith == V_UNIT && !traj.empty() && traj.front().toTile() != bpos && !hypo)
			{
				Tile *hitTile = _save->getTile(traj.front().toTile());
				blastBody = hitTile && hitTile->getUnit() == bu;
			}
			if ((collidesWith == V_UNIT && traj.front().toTile() == bpos) || blastBody || (hypo && collidesWith == V_EMPTY))
			{
				if (bu->getFaction() == _targetFaction)
				{
					++enemiesAffected;
				}

				efficacy += weight;
				ffUnits += weight;
				ffOwn = ffOwn || weight < 0;
				if (probe)
					note.units.push_back({ bu->getId(), (int)bu->getFaction(), (int)weight, 0 });
			}
			else if (probe)
			{
				note.units.push_back({ bu->getId(), (int)bu->getFaction(), (int)weight, 1 });
			}
		}
	}
	if (probe)
	{
		note.enemies = enemiesAffected;
		note.efficacy = efficacy;
	}
	_ffEnemies = enemiesAffected;
	if (ffTrade && ffOwn && ffUnits <= 0)
	{
		// AI3-FF (bench) bit 1: noted once a decision, when the engine's rules below would have said yes
		const bool engineYes = !(grenade && desperation < 6 && enemiesAffected < 2) && (enemiesAffected >= 10 || efficacy >= AIW_SCALE);
		if (engineYes && _ffNoteRec != AiProbe::nextRec())
		{
			_ffNoteRec = AiProbe::nextRec();
			AiProbe::note(attackingUnit, "ff.trade");
		}
		return done(0, "ff");
	}
	// don't throw grenades at single targets, unless morale is in the danger zone
	// or we're halfway towards panicking while bleeding to death.
	if (grenade && desperation < 6 && enemiesAffected < 2)
	{
		return done(0, "single");
	}

	if (enemiesAffected >= 10)
	{
		// Ignore loses if we can kill lot of enemies.
		return done(enemiesAffected, "mass");
	}
	else if (efficacy > 0)
	{
		// We kill more enemies than allies. Scale back to number of targets, can round down to zero
		return done(efficacy / AIW_SCALE, "sum");
	}
	else
	{
		return done(0, "neg");
	}
}

/**
 * Attempts to take a melee attack/charge an enemy we can see.
 * Melee targetting: we can see an enemy, we can move to it so we're charging blindly toward an enemy.
 */
void AIModule::meleeAction_r2()
{
	BattleActionCost attackCost(BA_HIT, _unit, _unit->getUtilityWeapon(BT_MELEE));
	if (!attackCost.haveTU())
	{
		// cannot make a melee attack - consider some other behaviour, like running away, or standing motionless.
		return;
	}
	if (_aggroTarget != 0 && !_aggroTarget->isOut())
	{
		if (knownAdjacent(_aggroTarget)
			&& !zeroEffectReject("melee_adj", BA_HIT, attackCost.weapon, _aggroTarget))
		{
			meleeAttack();
			return;
		}
	}
	int chargeReserve = std::min(_unit->getTimeUnits() - attackCost.Time, 2 * (_unit->getEnergy() - attackCost.Energy));
	int distance = (chargeReserve / 4) + 1;
	// O9 (BetterAI): distance2d leaves out the floor - a unit a floor above or below counted as adjacent and was charged
	// with no path; an adjacent one is taken only when the blow reaches it, and the first one found stays
	const bool oxceFixes = true; // A defect of the common rules, not under BetterAI
	_aggroTarget = 0;
	for (auto* bu : *_save->getUnits())
	{
		if (!validTarget(bu, true, true))
			continue;
		Position kp;
		int kdir = 0;
		const int kind = knownPlace(bu, "melee", kp, kdir);
		if (kind == 2)
			continue;
		int newDistance = Position::distance2d(_unit->getPosition(), kind == 1 ? kp : bu->getPosition());
		if (newDistance > 20)
			continue;
		//pick closest living unit that we can move to
		if ((newDistance < distance || (newDistance == 1 && (!oxceFixes || !_aggroTarget))) && !bu->isOut())
		{
			if (zeroEffectReject("melee_charge", BA_HIT, attackCost.weapon, bu))
				continue;
			if ((newDistance == 1 && (!oxceFixes || knownAdjacent(bu))) || selectPointNearTarget(bu, chargeReserve))
			{
				_aggroTarget = bu;
				_attackAction.type = BA_WALK;
				_unit->setCharging(_aggroTarget);
				distance = newDistance;
			}

		}
	}
	if (_aggroTarget != 0)
	{
		if (knownAdjacent(_aggroTarget))
		{
			meleeAttack();
		}
	}
	if (_traceAI && _aggroTarget) { Log(LOG_INFO) << "AIModule::meleeAction:" << " [target]: " << (_aggroTarget->getId()) << " at: "  << _attackAction.target; }
	if (_traceAI && _aggroTarget) { Log(LOG_INFO) << "CHARGE!"; }
}

namespace
{
/// AI3-LEEROY (bench, OXCE_AI_LEEROY_TU_FIX=1): Leeroy assigns a melee blow only if the unit can pay for it now,
/// the same check meleeAction() makes; otherwise the standard BA_NONE. Flag 0: no change.
bool leeroyHitUnaffordable_r2(BattleUnit *unit, BattleAction &attack)
{
	BattleActionCost hit(BA_HIT, unit, unit->getUtilityWeapon(BT_MELEE));
	if (hit.haveTU())
		return false;
	attack.type = BA_NONE;
	AiProbe::note(unit, ("leeroy.unaffordable tu" + std::to_string(unit->getTimeUnits()) + "/" + std::to_string(hit.Time)
		+ " en" + std::to_string(unit->getEnergy()) + "/" + std::to_string(hit.Energy)).c_str());
	return true;
}
}

/**
 * Attempts to take a melee attack/charge an enemy we can see.
 * Melee targetting: we can see an enemy, we can move to it so we're charging blindly toward an enemy.
 * Note: Differs from meleeAction() in calling selectPointNearTargetLeeroy() and ignoring some more checks.
 * @return How many candidates AI2-A rejected as proven ZERO (0 unless OXCE_AI_ZERO_EFFECT >= 2).
 */
int AIModule::meleeActionLeeroy_r2(bool canRun)
{
	int rejected = 0;
	if (_aggroTarget != 0 && !_aggroTarget->isOut())
	{
		if (knownAdjacent(_aggroTarget))
		{
			if (!zeroEffectReject("leeroy_adj", BA_HIT, _unit->getUtilityWeapon(BT_MELEE), _aggroTarget))
			{
				if (leeroyHitUnaffordable_r2(_unit, _attackAction))
					return rejected;
				meleeAttack();
				return rejected;
			}
			++rejected;
		}
	}
	int distance = 1000;
	const bool oxceFixes = true; // A defect of the common rules, not under BetterAI, as in meleeAction
	_aggroTarget = 0;
	for (auto* bu : *_save->getUnits())
	{
		if (!validTarget(bu, true, true))
			continue;
		Position kp;
		int kdir = 0;
		const int kind = knownPlace(bu, "melee", kp, kdir);
		if (kind == 2)
			continue;
		int newDistance = Position::distance2d(_unit->getPosition(), kind == 1 ? kp : bu->getPosition());
		//pick closest living unit
		if ((newDistance < distance || (newDistance == 1 && (!oxceFixes || !_aggroTarget))) && !bu->isOut())
		{
			if (zeroEffectReject("leeroy_charge", BA_HIT, _unit->getUtilityWeapon(BT_MELEE), bu))
			{
				++rejected;
				continue;
			}
			if ((newDistance == 1 && (!oxceFixes || knownAdjacent(bu))) || selectPointNearTargetLeeroy(bu, canRun))
			{
				_aggroTarget = bu;
				_attackAction.type = BA_WALK;
				_attackAction.run = canRun;
				_unit->setCharging(_aggroTarget);
				distance = newDistance;
			}

		}
	}
	if (_aggroTarget != 0)
	{
		if (knownAdjacent(_aggroTarget))
		{
			if (!leeroyHitUnaffordable_r2(_unit, _attackAction))
				meleeAttack();
		}
	}
	if (_traceAI && _aggroTarget) { Log(LOG_INFO) << "AIModule::meleeAction:" << " [target]: " << (_aggroTarget->getId()) << " at: " << _attackAction.target; }
	if (_traceAI && _aggroTarget) { Log(LOG_INFO) << "CHARGE!"; }
	return rejected;
}

/**
 * The route laid in _attackAction.waypoints, walked the way ProjectileFlyBState will fly it before the random drift.
 * Every segment takes the execution's own numbers: the first starts at TileEngine::getOriginVoxel, each next one where the
 * projectile of the previous one stops (Projectile::getPositionFromEnd(-1) of a full trajectory), the aim is
 * ProjectileFlyBState::launchTargetVoxel, the collision test is the line Projectile::calculateTrajectory draws (the
 * launcher excluded). The planner's own contract is "the route reaches the target": a route that meets an obstacle before
 * the target even with no drift at all is dropped.
 * No flight is played, no random number is taken, the drift is not predicted.
 * @return True when the launch is to be dropped.
 */
bool AIModule::launchRouteCheck()
{
	TileEngine *te = _save->getTileEngine();
	BattleAction action = _attackAction;
	action.type = BA_LAUNCH;
	std::list<Position> wps = action.waypoints;
	const Position last = wps.back();
	Position originVoxel;
	bool floor = false;
	int seg = 0;
	const int segs = (int)wps.size();
	while (!wps.empty())
	{
		++seg;
		action.target = wps.front();
		if (seg == 1)
		{
			originVoxel = te->getOriginVoxel(action, _save->getTile(_unit->getPosition()));
		}
		const Position targetVoxel = ProjectileFlyBState::launchTargetVoxel(action.target, floor);
		std::vector<Position> traj;
		const int test = te->calculateLineVoxel(originVoxel, targetVoxel, true, &traj, _unit);
		if (test == V_EMPTY || traj.empty())
		{
			if (wps.size() > 1 && !traj.empty())
			{
				// the cascade of ProjectileFlyBState::think: the next segment starts where this projectile stopped
				originVoxel = Projectile::getPositionFromEnd(traj, -1);
				const Position from = wps.front();
				wps.pop_front();
				floor = from == wps.front();
				continue;
			}
			return false;
		}
		// the explosion of ProjectileFlyBState::think: two steps back from the obstacle, at the unit itself
		const Position hitVoxel = Projectile::getPositionFromEnd(traj, test == V_UNIT ? 0 : -2);
		const Position hitTile = hitVoxel.toTile();
		Tile *tile = _save->getTile(hitTile);
		BattleUnit *hitUnit = 0;
		if (test == V_UNIT && tile)
		{
			hitUnit = tile->getOverlappingUnit(_save);
		}
		if (test == V_OUTOFBOUNDS || !tile)
		{
			return false;
		}
		if (hitUnit == _aggroTarget || (seg == segs && hitTile == last))
		{
			return false;
		}
		// an early collision: the execution cannot fly this route to the target
		return true;
	}
	return false;
}

/**
 * Attempts to fire a waypoint projectile at an enemy we, or one of our teammates sees.
 *
 * Waypoint targeting: pick from any units currently spotted by our allies.
 */
void AIModule::wayPointAction_r2()
{
	BattleActionCost attackCost(BA_LAUNCH, _unit, _attackAction.weapon);
	if (!attackCost.haveTU())
	{
		// cannot make a launcher attack - consider some other behaviour, like running away, or standing motionless.
		return;
	}
	// AI3-F (bench): OXCE_AI_BOT_SPECIAL - the bot launches only with BA_LAUNCH ammo loaded, only at a HOSTILE, and only
	// where its side honestly knows it (seen now, or remembered under FAIR_KNOWLEDGE). Off - as before.
	static const bool botSpecialOn = AiProbe::param("OXCE_AI_BOT_SPECIAL", 0) != 0;
	const bool bot = botSpecialOn && AiProbe::careful(_unit);
	if (bot && !_attackAction.weapon->getAmmoForAction(BA_LAUNCH))
	{
		AiProbe::note(_unit, "botwp.no_ammo");
		return;
	}
	// A launcher with nothing loaded for BA_LAUNCH plans no launch
	// (0 < ammo < spendPerShot is as empty as zero)
	if (!_attackAction.weapon->haveAmmoForActionNow(BA_LAUNCH) || !_attackAction.weapon->getAmmoForAction(BA_LAUNCH))
	{
		return;
	}
	_aggroTarget = 0;
	for (auto* bu : *_save->getUnits())
	{
		if (_aggroTarget != 0) break; // loop finished
		if (!validTarget(bu, true, true))
		{
			continue;
		}
		if (bot && (bu->getFaction() != FACTION_HOSTILE || (!AiProbe::fairKnowledge() && !bu->getVisible())))
		{
			continue;
		}
		// AI2-H FAIR KNOWLEDGE: the missile is planned to where this side knows the target to be
		const Position bp = knownPos(bu, "waypoint");
		if (bp.x < 0)
		{
			continue;
		}
		_save->getPathfinding()->calculate(_unit, bp, BAM_MISSILE, bu, -1);
		BattleItem* ammo = _attackAction.weapon->getAmmoForAction(BA_LAUNCH);
		if (_save->getPathfinding()->getStartDirection() != -1 &&
			explosiveEfficacy(bp, _unit, ammo->getRules()->getExplosionRadius({ BA_LAUNCH, _unit, _attackAction.weapon, ammo }), _attackAction.diff))
		{
			_aggroTarget = bu;
		}
		_save->getPathfinding()->abortPath();
	}

	if (_aggroTarget != 0)
	{
		_attackAction.type = BA_LAUNCH;
		_attackAction.updateTU();
		if (!_attackAction.haveTU())
		{
			_attackAction.type = BA_RETHINK;
			return;
		}
		_attackAction.waypoints.clear();

		int PathDirection;
		int CollidesWith;
		int maxWaypoints = _attackAction.weapon->getCurrentWaypoints();
		if (maxWaypoints == -1)
		{
			maxWaypoints = 6 + (_attackAction.diff * 2);
		}
		Position LastWayPoint = _unit->getPosition();
		Position LastPosition = _unit->getPosition();
		Position CurrentPosition = _unit->getPosition();
		Position DirectionVector;

		// AI2-H FAIR KNOWLEDGE: the path ends where this side knows the target to be; when that is not its place, the last
		// waypoint is put there as the target's body would have caught the line there
		const Position wpTarget = knownPos(_aggroTarget, "waypoint");
		// AI3-F: for the bot "hypothetical" is decided by what its side sees, not by the target's true place
		const bool wpHypo = bot ? !_aggroTarget->getVisible() : wpTarget != _aggroTarget->getPosition();
		_save->getPathfinding()->calculate(_unit, wpTarget, BAM_MISSILE, _aggroTarget, -1);
		PathDirection = _save->getPathfinding()->dequeuePath();
		while (PathDirection != -1 && (int)_attackAction.waypoints.size() < maxWaypoints)
		{
			LastPosition = CurrentPosition;
			_save->getPathfinding()->directionToVector(PathDirection, &DirectionVector);
			CurrentPosition = CurrentPosition + DirectionVector;
			Position voxelPosA ((CurrentPosition.x * 16)+8, (CurrentPosition.y * 16)+8, (CurrentPosition.z * 24)+16);
			Position voxelPosb ((LastWayPoint.x * 16)+8, (LastWayPoint.y * 16)+8, (LastWayPoint.z * 24)+16);
			CollidesWith = _save->getTileEngine()->calculateLineVoxel(voxelPosA, voxelPosb, false, nullptr, _unit);
			if (wpHypo && CurrentPosition == wpTarget)
			{
				_attackAction.waypoints.push_back(CurrentPosition);
				LastWayPoint = CurrentPosition;
			}
			else if (CollidesWith > V_EMPTY && CollidesWith < V_UNIT)
			{
				_attackAction.waypoints.push_back(LastPosition);
				LastWayPoint = LastPosition;
			}
			else if (CollidesWith == V_UNIT)
			{
				BattleUnit* target = _save->getTile(CurrentPosition)->getOverlappingUnit(_save);
				if (target == _aggroTarget && !wpHypo)
				{
					_attackAction.waypoints.push_back(CurrentPosition);
					LastWayPoint = CurrentPosition;
				}
			}
			PathDirection = _save->getPathfinding()->dequeuePath();
		}
		if (_attackAction.waypoints.empty())
		{
			// no waypoint was laid (front() of an empty list); the launch is not made, as before: the last waypoint is
			// not the target, so BA_RETHINK followed anyway (AUD05-016) - for every AI
			AiProbe::note(_unit, "botwp.no_waypoints");
			_attackAction.type = BA_RETHINK;
			return;
		}
		_attackAction.target = _attackAction.waypoints.front();
		if (LastWayPoint != wpTarget)
		{
			_attackAction.type = BA_RETHINK;
		}
		// step 5 G4 (L2S5): the execution turns the unit to the first waypoint first; a launch it cannot pay with that turn is not taken
		else if (foeFix() && _unit->getTimeUnits() < _attackAction.Time + _unit->getTurnCostTo(_attackAction.target))
		{
			_attackAction.type = BA_RETHINK;
		}
		// A route the execution cannot fly to the target is dropped the way a route that does not reach it is
		else if (!bot && launchRouteCheck())
		{
			_attackAction.type = BA_RETHINK;
		}
		// AI2-B2: the target and the waypoints, read only
		AiProbe::blastWaypoints(_unit, _aggroTarget, _attackAction.waypoints);
	}
}

/**
 * Attempts to fire at an enemy we can see.
 *
 * Regular targeting: we can see an enemy, we have a gun, let's try to shoot.
 */
void AIModule::projectileAction_r2()
{
	_attackAction.target = knownPos(_aggroTarget, "shot");
	auto testEffect = [&](BattleActionCost& cost)
	{
		if (cost.haveTU())
		{
			BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(cost);
			if (attack.damage_item == nullptr)
			{
				cost.clearTU();
			}
			else
			{
				int radius = attack.damage_item->getRules()->getExplosionRadius(attack);
				const int eff = radius != 0 ? explosiveEfficacy(_attackAction.target, _unit, radius, _attackAction.diff) : -1;
				if (radius != 0)
				{
					aoeEfficacyTrace("normal_shot", cost.type, cost.weapon, attack.damage_item, _aggroTarget, _attackAction.target, radius, false, eff, false);
				}
				if (radius != 0 && eff == 0)
				{
					cost.clearTU();
				}
				else if (radius == 0 && zeroEffectReject("shot", cost.type, cost.weapon, _aggroTarget))
				{
					cost.clearTU();
				}
			}
		}
	};

	int distance = Position::distance2d(_unit->getPosition(), _attackAction.target);
	_attackAction.type = BA_RETHINK;

	BattleActionCost costAuto(BA_AUTOSHOT, _attackAction.actor, _attackAction.weapon);
	BattleActionCost costSnap(BA_SNAPSHOT, _attackAction.actor, _attackAction.weapon);
	BattleActionCost costAimed(BA_AIMEDSHOT, _attackAction.actor, _attackAction.weapon);

	testEffect(costAuto);
	testEffect(costSnap);
	testEffect(costAimed);

	// step 5 G3 (L2S5): an arcing shot (flamethrower, grenade launcher, spit) is planned only if an arc lands - the check the
	// executor's calculateThrow makes first and reaction fire already makes (TileEngine::arcShotPossible); no RNG
	if (foeFix())
	{
		auto arcCheck = [&](BattleActionCost& cost)
		{
			if (cost.haveTU() && cost.weapon && cost.weapon->getArcingShot(cost.type))
			{
				BattleAction arc = _attackAction;
				arc.type = cost.type;
				arc.weapon = cost.weapon;
				if (!_save->getTileEngine()->arcShotPossible(arc))
				{
					cost.clearTU();
				}
			}
		};
		arcCheck(costAuto);
		arcCheck(costSnap);
		arcCheck(costAimed);
	}

	// AI3-FF (bench): OXCE_AI_FF_RISK bit 4 - no shot along a line past an explosive part whose blast would reach our own side
	static const int ffRisk = (int)AiProbe::param("OXCE_AI_FF_RISK", 0);
	if ((ffRisk & 4) && (costAuto.haveTU() || costSnap.haveTU() || costAimed.haveTU()) && ffLineRisk(_attackAction.target))
	{
		costAuto.clearTU();
		costSnap.clearTU();
		costAimed.clearTU();
		if (_ffSecRec != AiProbe::nextRec())
		{
			_ffSecRec = AiProbe::nextRec();
			AiProbe::note(_unit, "ff.sec");
		}
	}

	// Is the unit willingly waiting outside of weapon's range (e.g. ninja camouflaged in ambush)?
	bool waitIfOutsideWeaponRange = _unit->getGeoscapeSoldier() ? false : _unit->getUnitRules()->waitIfOutsideWeaponRange();

	// Do we want to use the extended firing mode scoring?
	bool extendedFireModeChoiceEnabled = _save->getMod()->getAIExtendedFireModeChoice();
	if (!waitIfOutsideWeaponRange && extendedFireModeChoiceEnabled)
	{
		// Note: this will also check for the weapon's max range
		BattleActionCost costThrow; // Not actually checked here, just passed to extendedFireModeChoice as a necessary argument
		extendedFireModeChoice(costAuto, costSnap, costAimed, costThrow, false);
		return;
	}

	// Do we want to check if the weapon is in range?
	bool aiRespectsMaxRange = _save->getMod()->getAIRespectMaxRange();
	if (!waitIfOutsideWeaponRange && aiRespectsMaxRange)
	{
		// If we want to check and it's not in range, perhaps we should re-think shooting
		int distanceSq = _unit->distance3dToPositionSq(_attackAction.target);
		if (_attackAction.weapon->getRules()->isOutOfRange(distanceSq))
		{
			return;
		}
	}

	// vanilla
	if (distance < 4)
	{
		if (costAuto.haveTU())
		{
			_attackAction.type = BA_AUTOSHOT;
			return;
		}
		if (!costSnap.haveTU())
		{
			if (costAimed.haveTU())
			{
				_attackAction.type = BA_AIMEDSHOT;
			}
			return;
		}
		_attackAction.type = BA_SNAPSHOT;
		return;
	}


	if (distance > 12)
	{
		if (costAimed.haveTU())
		{
			_attackAction.type = BA_AIMEDSHOT;
			return;
		}
		if (distance < 20 && costSnap.haveTU())
		{
			_attackAction.type = BA_SNAPSHOT;
			return;
		}
	}

	if (costSnap.haveTU())
	{
		_attackAction.type = BA_SNAPSHOT;
		return;
	}
	if (costAimed.haveTU())
	{
		_attackAction.type = BA_AIMEDSHOT;
		return;
	}
	if (costAuto.haveTU())
	{
		_attackAction.type = BA_AUTOSHOT;
	}
}

/**
 * L4 (063): projectileAction found no mode of the shot at the nearest target (out of range in 3D, no ammo for the shot,
 * a zero effect). The other targets the unit sees are tried in the order selectNearestTarget takes them (nearest first,
 * the same ray, the same knowledge of the side, the same tie-break), each by projectileAction itself; the first with a
 * shot is taken. None - the target and the plan are what they were, and the old way (a fire point, cover) goes on.
 * A target given up leaves nothing behind: the plan is restored before the next one is tried.
 */
void AIModule::projectileOtherTargets()
{
	BattleUnit *const first = _aggroTarget;
	const BattleAction keep = _attackAction;
	const int closest = _closestDist;
	std::vector<BattleUnit*> tried(1, first);
	_nearestSkip = &tried;
	while (selectNearestTarget())
	{
		BattleUnit *const next = _aggroTarget;
		projectileAction();
		if (_attackAction.type != BA_RETHINK)
		{
			_nearestSkip = nullptr;
			return;
		}
		_attackAction = keep;
		tried.push_back(next);
	}
	_nearestSkip = nullptr;
	_aggroTarget = first;
	_attackAction = keep;
	_closestDist = closest;
}

void AIModule::extendedFireModeChoice_r2(BattleActionCost& costAuto, BattleActionCost& costSnap, BattleActionCost& costAimed, BattleActionCost& costThrow, bool checkLOF)
{
	std::vector<BattleActionType> attackOptions = { };
	// step 1 A7 (L2S1): the execution turns the enemy to its target first and charges the turn (as for a throw below) - a shot it
	// cannot pay together with that turn is not an option
	const int shotTurnTu = foeFix() ? _unit->getTurnCostTo(_attackAction.target) : 0;
	auto pays = [&](BattleActionCost &c)
	{
		if (!c.haveTU())
			return false;
		if (shotTurnTu == 0 || _unit->getTimeUnits() >= c.Time + shotTurnTu)
			return true;
		return false;
	};
	if (pays(costAimed))
	{
		attackOptions.push_back(BA_AIMEDSHOT);
	}
	if (pays(costAuto))
	{
		attackOptions.push_back(BA_AUTOSHOT);
	}
	if (pays(costSnap))
	{
		attackOptions.push_back(BA_SNAPSHOT);
	}
	if (costThrow.haveTU())
	{
		attackOptions.push_back(BA_THROW);
	}

	BattleActionType chosenAction = BA_RETHINK;
	BattleAction testAction = _attackAction;
	int score = 0;

	// AI3-E (bench): OXCE_AI_FIRE_MODE_EV - the modes the old score allows (above 0) are compared by the expected damage this
	// turn (fireModeEffect) instead of accuracy x shots x base TU / cost; the same RNG draws and the AUTO bonus follow. A mode
	// that cannot be modelled (a throw, an area, the side unknown) or no expected damage at all - the old score for the whole
	// choice, so no attack is lost. Off - the old loop as it was.
	// 2 - the negative control of the bench only: the least expected damage wins.
	static const int fireModeEvMode = AiProbe::param("OXCE_AI_FIRE_MODE_EV", 0);
	static const bool fireModeEv = fireModeEvMode != 0;
	std::vector<int> evOld, evNew;
	bool evUse = false;
	int evNewMax = 0;
	const char *evWhy = "";
	if (fireModeEv)
	{
		double evMax = 0.0;
		bool modelled = true;
		for (auto& i : attackOptions)
		{
			testAction.type = i;
			if (i == BA_THROW)
			{
				if (!_grenade)
				{
					evOld.push_back(0);
					evNew.push_back(0);
					continue;
				}
				testAction.weapon = _unit->getGrenadeFromBelt(_save);
			}
			else
			{
				testAction.weapon = _attackAction.weapon;
			}
			const int old = scoreFiringMode(&testAction, _aggroTarget, checkLOF);
			double ev = 0.0;
			if (old > 0 && modelled)
			{
				const char *why = "";
				ev = fireModeEffect(&testAction, _aggroTarget, why);
				if (ev < 0.0)
				{
					modelled = false;
					evWhy = why;
					ev = 0.0;
				}
			}
			evMax = std::max(evMax, ev);
			evOld.push_back(old);
			// thousandths, at least 100 so that the noise (down to 50 %) never zeroes a mode with an effect; capped so that the
			// noise and the AUTO bonus cannot overflow
			const int scaled = ev > 0.0 ? (int)std::min(1000000L, std::max(100L, std::lround(ev * 1000.0))) : 0;
			evNew.push_back(scaled);
			evNewMax = std::max(evNewMax, scaled);
		}
		evUse = modelled && evMax > 0.0;
		if (modelled && !evUse)
		{
			evWhy = "no_effect";
		}
	}
	BattleActionType evOldChosen = BA_RETHINK;
	int evOldScore = 0;
	size_t evIndex = 0;

	for (auto& i : attackOptions)
	{
		const size_t k = evIndex++;
		testAction.type = i;
		if (i == BA_THROW)
		{
			if (_grenade)
			{
				testAction.weapon = _unit->getGrenadeFromBelt(_save);
				// The execution charges the turn to the target first; a throw the unit cannot pay together
				// with that turn is not an option
				const int turnTu = _unit->getTurnCostTo(_attackAction.target);
				if (_unit->getTimeUnits() < costThrow.Time + turnTu)
				{
					continue;
				}
			}
			else
			{
				continue;
			}
		}
		else
		{
			testAction.weapon = _attackAction.weapon;
		}
		int newScore = fireModeEv ? evOld[k] : scoreFiringMode(&testAction, _aggroTarget, checkLOF);

		// Add a random factor to the firing mode score based on intelligence
		// An intelligence value of 10 will decrease this random factor to 0
		// Default values for and intelligence value of 0 will make this a 50% to 150% roll
		int intelligenceModifier = _save->getMod()->getAIFireChoiceIntelCoeff() * std::max(10 - _unit->getIntelligence(), 0);
		const int noise = 100 + RNG::generate(-intelligenceModifier, intelligenceModifier);
		const int aggro = 100 + (_unit->getAggression() - 1) * _save->getMod()->getAIFireChoiceAggroCoeff();
		if (fireModeEv)
		{
			// the old choice under the same draw, for the record
			int oldScore = newScore * noise / 100;
			if (i == BA_AUTOSHOT)
			{
				oldScore = oldScore * aggro / 100;
			}
			if (oldScore > evOldScore)
			{
				evOldScore = oldScore;
				evOldChosen = i;
			}
			if (evUse)
			{
				newScore = evOld[k] <= 0 ? 0 : fireModeEvMode == 2 ? evNewMax + 100 - evNew[k] : evNew[k];
			}
		}
		newScore = newScore * noise / 100;

		// More aggressive units get a modifier to the score for autoshots
		// Aggression = 0 lowers the score, aggro = 1 is no modifier, aggro > 1 bumps up the score by 5% (configurable) for each increment over 1
		if (i == BA_AUTOSHOT)
		{
			newScore = newScore * aggro / 100;
		}

		if (newScore > score)
		{
			score = newScore;
			chosenAction = i;
		}

		if (_traceAI)
		{
			Log(LOG_INFO) << "Evaluate option " << (int)i << ", score = " << newScore;
		}
	}

	if (fireModeEv && !attackOptions.empty())
	{
		// AI3-E: fmode.ev <chosen> <old choice under the same draw>; fmode.ev.fb <why> - the old score decided
		const std::string evNote = evUse ? "fmode.ev " + std::to_string((int)chosenAction) + " " + std::to_string((int)evOldChosen)
			: std::string("fmode.ev.fb ") + evWhy;
		AiProbe::note(_unit, evNote.c_str());
	}
	_probeScore = score;
	_attackAction.type = chosenAction;
}

/**
 * Evaluates whether to throw a grenade at an enemy (or group of enemies) we can see.
 */
void AIModule::grenadeAction_r2()
{
	// every grenade the unit may use by now, in the order getGrenadeFromBelt takes them (so the first one decides as
	// before); the next one is asked only when this one gives no throw - too dear, nothing in its blast, out of reach
	for (auto* grenade : *_unit->getInventory())
	{
		if (grenade->getRules()->isGrenadeOrProxy() && _save->getTurn() >= grenade->getRules()->getAIUseDelay(_save->getMod())
			&& grenadeThrow(grenade))
		{
			return;
		}
	}
}

/**
 * Plans the throw of this grenade, as grenadeAction did with the first one.
 * @return True when a throw was planned (or handed to ffThrowOrShot).
 */
bool AIModule::grenadeThrow(BattleItem *grenade)
{
	BattleAction action;
	action.weapon = grenade;
	action.type = BA_THROW;
	action.actor = _unit;

	action.updateTU();
	action.Time += 4; // 4TUs for picking up the grenade
	action += _unit->getActionTUs(BA_PRIME, grenade);
	// do we have enough TUs to prime and throw the grenade?
	if (action.haveTU())
	{
		int radius = grenade->getRules()->getExplosionRadius(BattleActionAttack::GetBeforeShoot(action));
		const Position grenadeAt = knownPos(_aggroTarget, "grenade");
		const int eff = grenadeAt.x < 0 ? 0 : explosiveEfficacy(grenadeAt, _unit, radius, _attackAction.diff, true);
		aoeEfficacyTrace("normal_grenade", BA_THROW, grenade, grenade, _aggroTarget, grenadeAt, radius, true, eff, false);
		if (eff)
		{
			action.target = grenadeAt;
		}
		else if (!getNodeOfBestEfficacy(&action, radius))
		{
			return false;
		}
		else
		{
			_probeSource = "grenade.node";
		}
		std::vector<std::pair<Position, int>> shifts;
		if (grenade->getRules()->getBattleType() == BT_PROXIMITYGRENADE)
		{
			// let's try to not throw the proxy below xcom's feet, otherwise they'll just throw it straight back :)
			if (action.target.x < _save->getMapSizeX() - 1) shifts.push_back(std::make_pair(Position(1, 0, 0), _unit->distance3dToPositionSq(action.target + Position(1, 0, 0))));
			if (action.target.y < _save->getMapSizeY() - 1) shifts.push_back(std::make_pair(Position(0, 1, 0), _unit->distance3dToPositionSq(action.target + Position(0, 1, 0))));
			if (action.target.x > 0) shifts.push_back(std::make_pair(Position(-1, 0, 0), _unit->distance3dToPositionSq(action.target + Position(-1, 0, 0))));
			if (action.target.y > 0) shifts.push_back(std::make_pair(Position(0, -1, 0), _unit->distance3dToPositionSq(action.target + Position(0, -1, 0))));
			//RNG::shuffle(shifts);
			std::sort(shifts.begin(), shifts.end(), [](auto& left, auto& right) {
				return left.second < right.second;
			});
			// PS: if someone wants to calculate a better target spot (based on multiple enemies, RNG, day of the week or position of the stars), be my guest
		}
		else
		{
			// normal grenade
			shifts.push_back(std::make_pair(Position(0, 0, 0), 0));
		}
		Position originVoxel = _save->getTileEngine()->getOriginVoxel(action, 0);
		for (auto& shift : shifts)
		{
			Position targetTile = action.target + shift.first;
			// step 5 G2 (L2S5): no throw at a cell the executor refused from this tile this unit-turn
			if (foeFix() && throwFailedHere(targetTile))
			{
				continue;
			}
			Position targetVoxel = plannerThrowVoxel(_save, targetTile);
			// The execution charges the turn to the target first; a throw the unit cannot pay together
			// with that turn is not taken
			const int turnTu = _unit->getTurnCostTo(targetTile);
			if (_unit->getTimeUnits() < action.Time + turnTu)
			{
				continue;
			}
			// are we within range?
			if (_save->getTileEngine()->validateThrow(action, originVoxel, targetVoxel, _save->getDepth()))
			{
				// AI3-FF (bench): OXCE_AI_FF_RISK bit 2 - the throw waits for the shot (ffThrowOrShot) instead of taking the
				// rifle's place; it still takes the melee's, as before
				static const int ffRisk = (int)AiProbe::param("OXCE_AI_FF_RISK", 0);
				if ((ffRisk & 2) && _rifle)
				{
					_ffThrow = true;
					_ffThrowNode = !eff;
					_ffThrowEnemies = eff ? _ffEnemies : 0;
					_ffThrowAt = targetTile;
					_ffThrowItem = grenade;
					_melee = false;
					return true;
				}
				_attackAction.weapon = grenade;
				_attackAction.target = targetTile;
				_attackAction.type = BA_THROW;
				_rifle = false;
				_melee = false;
				return true;
			}
		}
	}
	return false;
}

/**
 * Attempts a psionic attack on an enemy we "know of".
 *
 * Psionic targetting: pick from any of the "exposed" units.
 * Exposed means they have been previously spotted, and are therefore "known" to the AI,
 * regardless of whether we can see them or not, because we're psychic.
 * @return True if a psionic attack is performed.
 */
bool AIModule::psiAction_r2()
{
	BattleItem *item = _unit->getUtilityWeapon(BT_PSIAMP);
	if (!item)
	{
		return false;
	}
	// step 5 H12 (L2S5): the game's own rule for the item (psiRequired with no psi skill, water/land only), as for any unit's use
	if (foeFix() && !_save->canUseWeapon(item, _unit, false, BA_NONE))
	{
		return false;
	}

	// The item's AI use delay is asked before the psi attack is planned, so
	// a psi attack think() would refuse does not cut the ordinary attack's planning short
	if (_save->getTurn() < item->getRules()->getAIUseDelay(_save->getMod()))
	{
		return false;
	}

	const int costLength = 3;
	BattleActionCost cost[costLength] =
	{
		BattleActionCost(BA_USE, _unit, item),
		BattleActionCost(BA_PANIC, _unit, item),
		BattleActionCost(BA_MINDCONTROL, _unit, item),
	};
	bool have = false;
	for (int j = 0; j < costLength; ++j)
	{
		if (cost[j].Time > 0)
		{
			cost[j].Time += _escapeTUs;
			cost[j].Energy += _escapeEnergy; // 077 (stand): was _escapeTUs / 2
			have |= cost[j].haveTU();
		}
	}
	bool LOSRequired = item->getRules()->isLOSRequired();
	static const bool botSpecialOn = AiProbe::param("OXCE_AI_BOT_SPECIAL", 0) != 0;
	const bool botPsi = botSpecialOn && AiProbe::careful(_unit);

	_aggroTarget = 0;
		// don't let mind controlled soldiers mind control other soldiers.
	if (_unit->getOriginalFaction() == _unit->getFaction()
		// and we have the required 25 TUs and can still make it to cover
		&& have
		// and we didn't already do a psi action this round
		&& !_didPsi)
	{
		int weightToAttack = 0;
		BattleActionType typeToAttack = BA_NONE;

		for (auto* bu : *_save->getUnits())
		{
			// don't target tanks
			if (bu->getArmor()->getSize() == 1 &&
				validTarget(bu, true, false) &&
				// they must be player units
				bu->getOriginalFaction() != _unit->getFaction() &&
				(!LOSRequired || AiProbe::upstreamSees(_unit, bu, 0)) && // UPSTREAM_VIS (bench, upstream 613ec4a28)
				// AI3-F (bench): OXCE_AI_BOT_SPECIAL - the bot's psi only at a target it sees, which the amp may target
				(!botPsi || (bu->getVisible() && item->getRules()->isTargetAllowed(bu->getFaction(), _unit->getFaction()))))
			{
				BattleUnit *victim = bu;
				// AI2-H FAIR KNOWLEDGE: the victim is weighed where this side knows it to be
				Position kp;
				int kdir = 0;
				const int kind = knownPlace(victim, "psi", kp, kdir);
				if (kind == 2)
				{
					continue;
				}
				AiKnownPlace known(_save, victim, kind, kp, kdir);
				if (item->getRules()->isOutOfRange(_unit->distance3dToUnitSq(victim)))
				{
					continue;
				}
				for (int j = 0; j < costLength; ++j)
				{
					// can't use this attack.
					if (!cost[j].haveTU())
					{
						continue;
					}

					int weightToAttackMe = _save->getTileEngine()->psiAttackCalculate({ cost[j].type, _unit, item, item }, victim);

					// low chance we hit this target.
					if (weightToAttackMe < 0)
					{
						continue;
					}

					// different bonus per attack.
					if (cost[j].type == BA_MINDCONTROL)
					{
						// target cannot be mind controlled
						if (victim->getUnitRules() && !victim->getUnitRules()->canBeMindControlled()) continue;

						int controlOdds = 40;
						int morale = victim->getMorale();
						int bravery = victim->reduceByBravery(10);
						if (bravery > 6)
							controlOdds -= 15;
						if (bravery < 4)
							controlOdds += 15;
						if (morale >= 40)
						{
							if (morale - 10 * bravery < 50)
								controlOdds -= 15;
						}
						else
						{
							controlOdds += 15;
						}
						if (!morale)
						{
							controlOdds = 100;
						}
						if (RNG::percent(controlOdds))
						{
							weightToAttackMe += 60;
						}
						else
						{
							continue;
						}
					}
					else if (cost[j].type == BA_USE)
					{
						if (RNG::percent(80 - _attackAction.diff * 10)) // Star gods have mercy on us.
						{
							continue;
						}
						BattleActionAttack attack = BattleActionAttack{ BA_USE, _unit, item, item };
						int radius = item->getRules()->getExplosionRadius(attack);
						if (radius > 0)
						{
							int efficity = explosiveEfficacy(victim->getPosition(), _unit, radius, _attackAction.diff);
							if (efficity)
							{
								weightToAttackMe += 2 * efficity * _intelligence; //bonus for boom boom.
							}
							else
							{
								continue;
							}
						}
						else
						{
							weightToAttackMe += item->getRules()->getPowerBonus(attack);
						}
					}
					else if (cost[j].type == BA_PANIC)
					{
						// target cannot be panicked
						if (victim->getUnitRules() && !victim->getUnitRules()->canPanic()) continue;
						// nor can one whose armor makes it immune to fear: the attack takes no morale (BattleUnit::moraleChange)
						if (!victim->isFearable()) continue;
						// step 1 H1 (L2S1): the enemy panics one unit at most twice a turn
						if (foeFix() && _save->aiPanics(victim->getId()) >= 2)
						{
							continue;
						}

						weightToAttackMe += 40;
					}

					if (weightToAttackMe > weightToAttack)
					{
						typeToAttack = cost[j].type;
						weightToAttack = weightToAttackMe;
						_aggroTarget = victim;
					}
				}
			}
		}

		if (!_aggroTarget || !weightToAttack) return false;

		// An ordinary attack the unit cannot pay for (or a mode the weapon has
		// not) is not compared with the psi attack, exactly as a mode without ammunition never was. No roll is added:
		// the frequency of psi attacks of a unit whose weapon has nothing to compare stays as it was.
		if (_visibleEnemies && _attackAction.weapon)
		{
			BattleActionType actions[] = {
				BA_AIMEDSHOT,
				BA_AUTOSHOT,
				BA_SNAPSHOT,
				BA_HIT,
			};
			for (BattleActionType action : actions)
			{
				auto* ammo = _attackAction.weapon->getAmmoForAction(action);
				if (!ammo)
				{
					continue;
				}
				// "there is ammo" is not "there is enough for a shot"
				// (spendPerShot > 1, a recharging clip at zero): the executor would refuse this mode
				if (!_attackAction.weapon->haveAmmoForActionNow(action))
				{
					continue;
				}
				BattleActionCost wcost(action, _unit, _attackAction.weapon);
				if (wcost.Time <= 0 || !wcost.haveTU())
				{
					continue;
				}

				int weightPower = ammo->getRules()->getPowerBonus({ action, _attackAction.actor, _attackAction.weapon, ammo });
				if (action == BA_HIT)
				{
					// prefer psi over melee
					weightPower /= 2;
				}
				else
				{
					// prefer machine guns
					weightPower *= _attackAction.weapon->getActionConf(action)->shots;
				}
				if (weightPower >= weightToAttack)
				{
					return false;
				}
			}
		}
		else if (RNG::generate(35, 155) >= weightToAttack)
		{
			return false;
		}

		if (_traceAI)
		{
			Log(LOG_INFO) << "making a psionic attack this turn";
		}

		_probeScore = weightToAttack;
		_psiAction.type = typeToAttack;
		_psiAction.target = knownPos(_aggroTarget, "psi");
		_psiAction.weapon = item;
		return true;
	}
	return false;
}

/**
 * Performs a melee attack action.
 */
void AIModule::meleeAttack_r2()
{
	Position kp;
	int kdir = 0;
	const Position at = knownPlace(_aggroTarget, "melee", kp, kdir) == 1 ? kp : _aggroTarget->getPosition();
	_unit->lookAt(at + Position(_unit->getArmor()->getSize()-1, _unit->getArmor()->getSize()-1, 0), false);
	const int dirBefore = _unit->getDirection();
	while (_unit->getStatus() == STATUS_TURNING)
		_unit->turn();
	// The same as in setupPatrol - the view follows the facing changed while planning
	if (_unit->getDirection() != dirBefore)
	{
		_save->getTileEngine()->calculateFOV(_unit);
	}
	if (_traceAI) { Log(LOG_INFO) << "Attack unit: " << _aggroTarget->getId(); }
	_attackAction.target = at;
	_attackAction.type = BA_HIT;
	_attackAction.weapon = _unit->getUtilityWeapon(BT_MELEE);
}

/**
 * We have a dichotomy on our hands: we have a ranged weapon and melee capability.
 * let's make a determination on which one we'll be using this round.
 */
void AIModule::selectMeleeOrRanged_r2()
{
	BattleItem *range = _attackAction.weapon;
	BattleItem *melee = _unit->getUtilityWeapon(BT_MELEE);

	if (!melee || !melee->haveAnyAmmo())
	{
		// no idea how we got here, but melee is definitely out of the question.
		_melee = false;
		return;
	}
	if (!range || !range->haveAnyAmmo())
	{
		_rifle = false;
		return;
	}
	// a blow the unit cannot pay for now is given up by meleeAction at once, and the gun would be lost with it
	if (!BattleActionCost(BA_HIT, _unit, melee).haveTU())
	{
		_melee = false;
		return;
	}

	const RuleItem *meleeRule = melee->getRules();

	int meleeOdds = 10;

	int dmg = _aggroTarget->reduceByResistance(meleeRule->getPowerBonus(BattleActionAttack::GetBeforeShoot(BA_HIT, _unit, melee)), meleeRule->getDamageType()->ResistType);

	if (dmg > 50)
	{
		meleeOdds += (dmg - 50) / 2;
	}
	if ( _visibleEnemies > 1 )
	{
		meleeOdds -= 20 * (_visibleEnemies - 1);
	}

	if (meleeOdds > 0 && _unit->getHealth() >= 2 * _unit->getBaseStats()->health / 3)
	{
		if (_unit->getAggression() == 0)
		{
			meleeOdds -= 20;
		}
		else if (_unit->getAggression() > 1)
		{
			meleeOdds += 10 * _unit->getAggression();
		}

		if (RNG::percent(meleeOdds))
		{
			_rifle = false;
			_attackAction.weapon = melee;
			reachableWithAttack(BattleActionCost(BA_HIT, _unit, melee));
			return;
		}
	}
	_melee = false;
}

/**
 * Checks nearby nodes to see if they'd make good grenade targets
 * @param action contains our details one weapon and user, and we set the target for it here.
 * @return if we found a viable node or not.
 */
bool AIModule::getNodeOfBestEfficacy_r2(BattleAction *action, int radius)
{
	int bestScore = 2;
	Position originVoxel = _save->getTileEngine()->getSightOriginVoxel(_unit);
	Position targetVoxel;
	for (const auto* node : *_save->getNodes())
	{
		if (node->isDummy())
		{
			continue;
		}
		int dist = Position::distance2d(node->getPosition(), _unit->getPosition());
		if (dist <= 20 && dist > radius &&
			_save->getTileEngine()->canTargetTile(&originVoxel, _save->getTile(node->getPosition()), O_FLOOR, &targetVoxel, _unit, false))
		{
			int nodePoints = 0;
			for (auto* bu : *_save->getUnits())
			{
				// AI2-H FAIR KNOWLEDGE: the units around the node are counted where this side knows them to be
				if (bu->isOut())
				{
					continue;
				}
				Position kp;
				int kdir = 0;
				const int kind = knownPlace(bu, "node", kp, kdir);
				if (kind == 2)
				{
					continue;
				}
				AiKnownPlace known(_save, bu, kind, kp, kdir);
				dist = Position::distance2d(node->getPosition(), bu->getPosition());
				// O11 (BetterAI): a unit on the blast's edge is in it, as explosiveEfficacy counts (<=)
				// A defect of the common rules, not under BetterAI
				if (!bu->isOut() && dist <= radius)
				{
					Position targetOriginVoxel = _save->getTileEngine()->getSightOriginVoxel(bu);
					if (_save->getTileEngine()->canTargetTile(&targetOriginVoxel, _save->getTile(node->getPosition()), O_FLOOR, &targetVoxel, bu, false))
					{
						if ((_unit->getFaction() == FACTION_HOSTILE && bu->getFaction() != FACTION_HOSTILE) ||
							(_unit->getFaction() == FACTION_NEUTRAL && bu->getFaction() == FACTION_HOSTILE))
						{
							if (bu->getTurnsSinceSpottedByFaction(_unit->getFaction()) <= _intelligence)
							{
								nodePoints++;
							}
						}
						else
						{
							nodePoints -= 2;
						}
					}
				}
			}
			if (nodePoints > bestScore)
			{
				bestScore = nodePoints;
				action->target = node->getPosition();
			}
		}
	}
	return bestScore > 2;
}

void AIModule::freePatrolTarget_r2()
{
	if (_toNode)
	{
		_toNode->freeNode();
		// the node is not this unit's any more: a unit knocked out (UnitDieBState) keeps no claim to it when it wakes up
		_toNode = 0;
	}
}

/**
 * AI2-B1 V0: an area attack picked by selectSpottedUnitForSniper passes the same explosiveEfficacy check the regular
 * branch passes: a throw as in grenadeAction (target = the unit's position, radius of the grenade's BA_THROW attack,
 * grenade = true), a shot as in projectileAction (radius of the shot's GetBeforeShoot attack, grenade = false).
 * Only the verdict is new here: no fallback node, no other mode, the candidate is just not offered.
 * Nothing is changed and no RNG is used; true only in mode 2 when the check says 0.
 */
bool AIModule::sniperAoeEfficacyReject_r2(const BattleAction &chosen, BattleUnit *target)
{
	// step 5 A8 (L2S5): the enemy's sniper branch passes the check the regular branches pass (mode 2)
	const int mode = foeFix() ? 2 : sniperAoeMode();
	if (mode < 1 || !target || !chosen.weapon)
	{
		return false;
	}
	const bool grenade = chosen.type == BA_THROW;
	if (!grenade && chosen.type != BA_AUTOSHOT && chosen.type != BA_SNAPSHOT && chosen.type != BA_AIMEDSHOT)
	{
		return false;
	}
	int radius = 0;
	BattleItem *damageItem = nullptr;
	if (grenade)
	{
		BattleActionCost cost(BA_THROW, _unit, chosen.weapon);
		radius = chosen.weapon->getRules()->getExplosionRadius(BattleActionAttack::GetBeforeShoot(cost));
		damageItem = chosen.weapon;
	}
	else
	{
		BattleActionCost cost(chosen.type, _unit, chosen.weapon);
		BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(cost);
		if (attack.damage_item == nullptr)
		{
			return false; // as in projectileAction: no ammo is not this check's business
		}
		radius = attack.damage_item->getRules()->getExplosionRadius(attack);
		damageItem = attack.damage_item;
	}
	if (radius == 0)
	{
		return false; // direct attack: unchanged, A2's zeroEffectReject already judged it
	}
	const Position tpos = target->getPosition();
	const int eff = explosiveEfficacy(tpos, _unit, radius, _attackAction.diff, grenade);
	const bool reject = mode >= 2 && eff == 0;
	aoeEfficacyTrace("sniper_aoe", chosen.type, chosen.weapon, damageItem, target, tpos, radius, grenade, eff, reject);
	return reject;
}
