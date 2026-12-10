/*
 * Copyright 2010-2026 OpenXcom Developers.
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
#include "AiProbe.h"
#include <algorithm>
#include <chrono>
#include <climits>
#include <iterator>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_map>
#include <memory>
#include <set>
#include <sstream>
#include <tuple>
#include <typeinfo>
#include "AiCandidates.h"
#include "AIModule.h"
#include "BattleState.h"
#include "BattlescapeGame.h"
#include "BattlescapeState.h"
#include "Camera.h"
#include "Map.h"
#include "Pathfinding.h"
#include "../Engine/Game.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/RNG.h"
#include "../Engine/Timer.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleDamageType.h"
#include "../Mod/RuleInventory.h"
#include "../Mod/RuleItem.h"
#include "../Mod/RuleSoldierBonus.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/Tile.h"
#include "TileEngine.h"
#include "KnowledgeArmor.h"
#include "../fmath.h"

#ifdef _WIN32
#define PROBE_ENVIRON _environ
#else
extern char **environ;
#define PROBE_ENVIRON environ
#endif

#ifdef OXCE_AI_DEV
/// The mark of a bench build: build.ps1 and release.ps1 stop a players' release whose exe has it. A string of its own,
/// so rewording a log line does not turn the check green.
extern "C" const char oxceAiDevBuildMark[] = "OXCE-AI-DEV-BUILD-MARK";
#endif

namespace OpenXcom
{

namespace AiProbe
{

DmgNote dmgNote;

// The grenade preparation think() owes for a planned throw; ProjectileFlyBState charges it when the throw starts
static int primeUnit = -1;
static const void *primeItem = 0;
void primeSet(int unitId, const void *item)
{
	primeUnit = unitId;
	primeItem = item;
}
bool primeTake(int unitId, const void *item)
{
	if (primeUnit != -1 && primeUnit == unitId && primeItem == item)
	{
		primeUnit = -1;
		return true;
	}
	return false;
}
// The AI's second pass begins when the selection wrapped round the unit vector - the order
// selectPlayerUnit really walks - not when the new unit's id is not above the left one's
static bool wrappedByPlace(SavedBattleGame *save, const BattleUnit *left, const BattleUnit *selected)
{
	const auto *units = save->getUnits();
	auto index = [units](const BattleUnit *u) { return (int)(std::find(units->begin(), units->end(), u) - units->begin()); };
	return index(selected) <= index(left);
}

/// R2: the BetterAI row "Honest and stronger enemy" is on and the unit is hostile.
bool r2Foe(const BattleUnit *unit)
{
	return unit && foeR2() && unit->getFaction() == FACTION_HOSTILE;
}

namespace
{
/// The deciding side's units have the target on their visible list now.
bool fairSeenNow(const SavedBattleGame *save, UnitFaction side, const BattleUnit *target)
{
	for (const auto *bu : *const_cast<SavedBattleGame *>(save)->getUnits())
	{
		if (bu->getFaction() == side && !bu->isOut())
		{
			const auto *vis = const_cast<BattleUnit *>(bu)->getVisibleUnits();
			if (std::find(vis->begin(), vis->end(), target) != vis->end())
			{
				return true;
			}
		}
	}
	return false;
}

/// A live unit of the side has a part of the target in its view sector and TileEngine::visible to it now: the proof that writes
/// the honest memory (TileEngine::calculateUnitsInFOV, AI_REVEAL_FOV), side-shared. Not asked while AiKnownPlace moved units.
bool fairFovNow(SavedBattleGame *save, UnitFaction side, BattleUnit *target)
{
	if (AiKnownPlace::any())
	{
		return false;
	}
	TileEngine *te = save->getTileEngine();
	const int size = target->getArmor()->getSize();
	for (auto *bu : *save->getUnits())
	{
		if (bu->getFaction() != side || bu->isOut() || bu == target)
		{
			continue;
		}
		const bool turret = Options::strafe && bu->getTurretType() > -1;
		for (int x = 0; x < size; ++x)
		{
			for (int y = 0; y < size; ++y)
			{
				const Position p = target->getPosition() + Position(x, y, 0);
				if (bu->checkViewSector(p, turret) && te->visible(bu, save->getTile(p)))
				{
					return true;
				}
			}
		}
	}
	return false;
}
}

// The honest place (R2 in the game, the flag or R2 on the bench): one definition for both builds
int fairPlace(const SavedBattleGame *save, const BattleUnit *decider, const BattleUnit *target, Position &known, int &dir)
{
	if (!decider || !target || !fairFor(decider->getFaction()))
	{
		return 0;
	}
	const UnitFaction side = decider->getFaction();
	if (target->getFaction() == side)
	{
		return 0;
	}
	Position seen;
	int seenDir = 0;
	const bool has = target->getAiSeen(side, seen, seenDir);
	if (side == FACTION_HOSTILE && save->isCheating() && target->getFaction() == FACTION_PLAYER)
	{
		// the cheat: the hostile side knows where the player units are now, as before; its memory stays as it was
		if (has && seen != target->getPosition())
		{
			fairNote(decider, target, "cheat", 3, seen, target->getPosition());
		}
		return 0;
	}
	if (!has)
	{
		return 2;
	}
	if (seen == target->getPosition())
	{
		return 0;
	}
	known = seen;
	dir = seenDir;
	return 1;
}

bool fairSideSeesNow(const SavedBattleGame *save, int side, const BattleUnit *target)
{
	return save && target && side >= 0 && side < FACTION_MAX && fairSeenNow(save, (UnitFaction)side, target);
}

int fairState(SavedBattleGame *save, const BattleUnit *decider, BattleUnit *target, Position &mem, int &dir)
{
	if (!save || !decider || !target || !fairFor(decider->getFaction()))
	{
		return FAIR_LEGACY;
	}
	const UnitFaction side = decider->getFaction();
	if (target->getFaction() == side)
	{
		return FAIR_LEGACY;
	}
	const bool has = target->getAiSeen(side, mem, dir);
	if (side == FACTION_HOSTILE && save->isCheating() && target->getFaction() == FACTION_PLAYER)
	{
		return FAIR_CHEAT;
	}
	if (fairSeenNow(save, side, target) || fairFovNow(save, side, target))
	{
		return FAIR_CURRENT;
	}
	return has ? FAIR_LAST_SEEN : FAIR_UNKNOWN;
}

#ifndef OXCE_AI_DEV

// a release build: the bench is not compiled in, every entry point does nothing - but BetterAI's (Options::oxceBetterAi,
// the BetterAI screen of the HD tab, docs/research/ai-mechanics/BETTERAI-PLAN.md): those read the options, and with
// BetterAI off each of them answers what its stub did, before any random number is drawn
namespace
{

/// What the player turned on, taken once: the AI reads its switches into static constants at their first use, so a change
/// takes effect after a restart (the rows of the screen say so).
struct BetterAi { bool fixes, ai3; };
const BetterAi &betterAi()
{
	// R2 (oxceBetterAiFoe) takes the place of both rows: the enemy of the tested line played with them off
	static const BetterAi on = { Options::oxceBetterAi && Options::oxceBetterAiFixes && !Options::oxceBetterAiFoe,
		Options::oxceBetterAi && Options::oxceBetterAiAi3 && !Options::oxceBetterAiFoe };
	return on;
}

/// The switches the player's AI3 plays with: the bench profile (AI3_PROFILE of the OXCE_AI_DEV part) without the honest
/// knowledge (FAIR_KNOWLEDGE, put off on 22.10), the player bot's switches, the speed-only ones (their decisions are the
/// same) and the stale patrol node (STALE_PATROL_NODE, STALE_EXACT), which is the fix O5 and goes with the fixes.
struct ProfileFlag { const char *name; double value; };
const ProfileFlag AI3_PLAYER[] = {
	{ "OXCE_AI_ZERO_EFFECT", 3 }, { "OXCE_AI_ZERO_HONEST", 2 }, { "OXCE_AI_SNIPER_AOE_EFFICACY", 2 },
	{ "OXCE_AI_EFFICACY_NO_DIFF", 1 }, { "OXCE_AI_RESERVE_AFFORDABLE", 2 }, { "OXCE_AI_HYPO_LOS", 1 },
	{ "OXCE_AI_MELEE_FIREPOINT_APPROACH", 1 }, { "OXCE_AI_LEEROY_STALE_FIX", 1 }, { "OXCE_AI_LEEROY_TU_FIX", 1 },
};

/// COUNTER_FIX (O3): the unit whose decision last raised the AI action counter (its id, turn and side).
int counterUnit = -1, counterTurn = -1, counterSide = -1;

/// BLOCKED_STEP (AI3): the first steps of a unit's path its walk found blocked, kept for that turn, tile and revision of
/// what its side knows; a new path is searched with them banned. The bench's memory without its counts and record.
struct BlockedSteps { int turn = -1; Position from; unsigned long long kr = 0; std::vector<int> dirs; };
std::map<int, BlockedSteps> blockedSteps;

int unitTurnOf(const SavedBattleGame *save)
{
	return save->getTurn() * 8 + (int)save->getSide();
}

/// FNV-1a over the bytes of 64-bit values, as the bench's StateHash.
struct RevisionHash
{
	uint64_t h = 1469598103934665603ULL;
	void add(long long v)
	{
		for (int i = 0; i < 8; ++i)
		{
			h = (h ^ (uint64_t)((v >> (i * 8)) & 0xff)) * 1099511628211ULL;
		}
	}
};

}

bool blastProbe() { return false; }
void blastBegin(SavedBattleGame *, const BattleActionAttack &, const Position &, int, int, const RuleDamageType *, int) {}
void blastTile(int, double, int) {}
void blastEnd(SavedBattleGame *) {}
bool blastBefore(const BattleUnit *, BlastPre &) { return false; }
void blastAfter(SavedBattleGame *, const BattleUnit *, const Position &, int, const BlastPre &) {}
void effDone(const EffNote &) {}
void blastWaypoints(const BattleUnit *, const BattleUnit *, const std::list<Position> &) {}
void blastDecision(SavedBattleGame *, const BattleUnit *, const BattleAction &, int) {}
bool active() { return false; }
bool harness() { return false; }
bool play() { return false; }
bool autoClose() { return false; }
bool fast() { return false; }
bool hdPace() { return true; }
bool lightSkip(const TileEngine *, const BattleUnit *) { return false; }
bool pathProf() { return false; }
void pathAsk(int, int, const BattleUnit *, const Position &, const Position &, int, const BattleUnit *, int, int, int, unsigned long long, int, int, long long, const void *) {}
bool reachWanted(const BattleUnit *, const BattleActionCost &) { return false; }
void reachTaken(SavedBattleGame *, std::vector<std::pair<int, int>> &&) {}
bool ambushProf() { return false; }
void ambushBegin(SavedBattleGame *, const BattleUnit *, const BattleUnit *) {}
void ambushNode(int) {}
void ambushMark() {}
void ambushOwn(bool, int, int) {}
void ambushEnemy(const Position &, bool, int, int, int, int, int, int) {}
void ambushScored(int, bool, bool) {}
void ambushEnd(bool, int, const Position &, int, bool) {}
int ambushMemo() { return 0; }
void ambushMemoNode(const Position &, bool, bool, int, int, int) {}
int bestCell() { return 0; }
bool cellProf() { return false; }
Pathfinding *cellPathfinding(SavedBattleGame *) { return nullptr; }
void cellSearch(SavedBattleGame *, const BattleUnit *, const char *, const CellStat &) {}
bool escapeProf() { return false; }
void escapeBegin(const BattleUnit *) {}
void escapeTarget() {}
void escapeMark() {}
void escapeProbe(const BattleUnit *, int) {}
bool escapeReachFirst() { return false; }
void escapeSkipped() {}
bool escapeAlt(const BattleUnit *) { return false; }
void escapeAltWrite(SavedBattleGame *, BattleUnit *, const std::vector<int> &, const Position &, int, int, bool,
	const std::function<int(const Position &)> &) {}
bool walkFovProf() { return false; }
void walkFovBefore(BattlescapeGame *, const BattleUnit *) {}
void walkFovAfter(BattlescapeGame *, const BattleUnit *) {}
void walkFovConfirm(BattlescapeGame *, const BattleUnit *) {}
int walkFovSkip() { return 0; }
bool walkFovKeep(BattlescapeGame *, const BattleUnit *) { return true; }
bool botTurn(const SavedBattleGame *) { return false; }
bool foeR2()
{
	static const bool on = Options::oxceBetterAi && Options::oxceBetterAiFoe;
	return on;
}
bool secondPassWrapped(SavedBattleGame *save, const BattleUnit *left, const BattleUnit *selected)
{
	return r2Foe(left) ? wrappedByPlace(save, left, selected) : selected->getId() <= left->getId();
}
void passStartNote(SavedBattleGame *, const BattleUnit *) {}
bool panicTurnFix() { return false; }
void panicState(SavedBattleGame *, bool) {}
void shotDivider(SavedBattleGame *, const BattleUnit *, double) {}
bool postWalkFix() { return false; }
bool upstreamSpot() { return betterAi().fixes; } // O6: upstream 6ee48e7d1
bool upstreamVis() { return betterAi().fixes; } // O6: upstream 613ec4a28
bool upstreamSees(const BattleUnit *viewer, const BattleUnit *target, int)
{
	if (upstreamVis())
	{
		return viewer->hasVisibleUnit(target);
	}
	const auto *vis = const_cast<BattleUnit *>(viewer)->getVisibleUnits();
	return std::find(vis->begin(), vis->end(), target) != vis->end();
}
bool postWalkAi(const SavedBattleGame *, const BattleUnit *, bool) { return false; }
void postWalkBegin(SavedBattleGame *, BattleUnit *, const BattleAction &, bool) {}
void postWalkEnd(SavedBattleGame *, const BattleUnit *, bool) {}
void postWalkMelee(const BattleUnit *) {}
bool counterFix() { return betterAi().fixes; } // O3
bool counterCheck(SavedBattleGame *save, const BattleUnit *unit, int counter)
{
	if ((!counterFix() && !r2Foe(unit)) || counter == 0)
	{
		return false;
	}
	// the counter is another unit's (or another turn's): reset
	return unit->getId() != counterUnit || save->getTurn() != counterTurn || (int)save->getSide() != counterSide;
}
void counterOwn(SavedBattleGame *save, const BattleUnit *unit, int)
{
	if (!counterFix() && !r2Foe(unit))
	{
		return;
	}
	counterUnit = unit->getId();
	counterTurn = save->getTurn();
	counterSide = (int)save->getSide();
}
bool astarCostFix() { return betterAi().fixes; } // O2
bool escapeSignFix() { return betterAi().fixes; } // O1
bool staleEscapeFix() { return betterAi().fixes; } // O4
bool oxceFixes() { return betterAi().fixes; } // O7-O14
long long battleSeed() { return -1; }
void think(BattlescapeState *, SavedBattleGame *) {}
void battleOver(BattlescapeState *, SavedBattleGame *, bool) {}
void beforeThink(SavedBattleGame *, BattleUnit *) {}
void logDecision(SavedBattleGame *, BattleUnit *, const BattleAction &) {}
void logState(SavedBattleGame *, const char *) {}
bool tactics(const BattleUnit *) { return false; }
bool careful(const BattleUnit *) { return false; }
bool evalFire(const BattleUnit *) { return false; }
bool pickUp(const BattleUnit *) { return false; }
bool watchPoint(SavedBattleGame *, const BattleUnit *, Position &) { return false; }
bool halfWalk(SavedBattleGame *, const BattleUnit *) { return false; }
int closeEnemies(SavedBattleGame *, const BattleUnit *, const Position &) { return 0; }
bool revive(SavedBattleGame *, BattleUnit *, BattleAction *, const std::vector<int> &) { return false; }
int turretsSeeing(SavedBattleGame *, BattleUnit *, const Position &) { return 0; }
bool flee(SavedBattleGame *, BattleUnit *, BattleAction *, const std::vector<int> &) { return false; }
int maxActions(const BattleUnit *) { return 2; }
double param(const char *name, double def)
{
	if (betterAi().ai3)
	{
		for (const auto &f : AI3_PLAYER)
		{
			if (strcmp(f.name, name) == 0)
				return f.value;
		}
	}
	return def;
}
int nextRec() { return 0; }
void tally(const BattleUnit *, const char *) {}
void note(const BattleUnit *, const char *) {}
void propose(const BattleUnit *, char, const char *, int, const BattleAction &) {}
void chosen(const BattleUnit *, char) {}
void modeOdds(const BattleUnit *, int, int, int, int, int, int) {}
void traceTile(const BattleUnit *, const char *, const Position &, int) {}
void walkPlanned(SavedBattleGame *, BattleUnit *, bool, bool) {}
void walkStop(const BattleUnit *, const char *, const Position &, int, int, int, int, int, SavedBattleGame *) {}
bool patrolOutOfEnergy(SavedBattleGame *, BattleUnit *, const BattleAction &, bool) { return false; }
bool patrolStunReserve(SavedBattleGame *, BattleUnit *, const BattleAction &, bool) { return false; }
int firepointPathOver(SavedBattleGame *, const BattleUnit *, int, int, Pathfinding *) { return 0; }
void firepointDropped(const BattleUnit *, int, int) {}
void firepointBlocked(BattleUnit *, const BattleAction &, int) {}
unsigned long long knownRevision(SavedBattleGame *save, const BattleUnit *unit)
{
	if (!betterAi().ai3)
	{
		return 0;
	}
	// the bench's revision: the units the side sees now (where they stand, whether out) and every tile's parts, doors,
	// fire and smoke - what the blocked step memory holds for
	RevisionHash h;
	for (const auto *bu : *save->getUnits())
	{
		if (bu->getFaction() != unit->getFaction() && bu->getTurnsSinceSpottedByFaction(unit->getFaction()) != 0)
		{
			continue;
		}
		h.add(bu->getId());
		h.add(bu->getPosition().x); h.add(bu->getPosition().y); h.add(bu->getPosition().z);
		h.add((int)bu->getStatus()); h.add(bu->isOut() ? 1 : 0);
	}
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *tile = save->getTile(i);
		for (int part = O_FLOOR; part < O_MAX; ++part)
		{
			int id = -1, set = -1;
			tile->getMapData(&id, &set, (TilePart)part);
			h.add(id * 256 + set);
			h.add(tile->isUfoDoorOpen((TilePart)part) ? 1 : 0);
		}
		h.add(tile->getFire()); h.add(tile->getSmoke());
	}
	return h.h;
}
bool firepointBlockedSalt() { return false; }
bool firepointTargetCell() { return false; }
void firepointTargetCellRejected(const BattleUnit *, const Position &, bool, const Position &) {}
bool knownOccupantPath() { return false; }
void knownOccupantDecided(const BattleUnit *, const BattleUnit *, int, int, const BattleUnit *, const char *) {}
void knownOccupantWalked(const BattleUnit *, const BattleUnit *, int, const Position &, bool) {}
bool knownOccupantPathV2() { return false; }
void knownOccupantV2Decided(const BattleUnit *, const char *, const BattleUnit *, bool, int, bool) {}
void knownOccupantV2Walked(const BattleUnit *, const char *, int, const Position &, bool) {}
bool patrolReuseProbe() { return false; }
void patrolReuseDecided(const BattleUnit *, const char *, const char *, bool, const std::string &) {}
bool patrolNoPathProbe() { return false; }
void patrolNoPathDecided(const BattleUnit *, const char *, bool) {}
bool stalePatrolNode() { return betterAi().fixes; } // O5
void stalePatrolChecked(const BattleUnit *, bool, const Position &, int, const Position &) {}
bool staleShadow() { return false; }
void staleShadowAsk(SavedBattleGame *, BattleUnit *, const Position &, bool, int, int, long long) {}
int staleExact() { return betterAi().fixes ? 1 : 0; } // O5: witnessReach where it proves the answer, else the full search
void staleExactAsked(const BattleUnit *, const Position &, int, int, int) {}
void blockedStepStop(SavedBattleGame *save, BattleUnit *unit, int dir)
{
	if (!betterAi().ai3 || !unit->getAIModule())
	{
		return;
	}
	const int turn = unitTurnOf(save);
	const unsigned long long kr = knownRevision(save, unit);
	BlockedSteps &m = blockedSteps[unit->getId()];
	if (m.turn == turn && m.from == unit->getPosition() && m.kr == kr)
	{
		if (std::find(m.dirs.begin(), m.dirs.end(), dir) == m.dirs.end()) m.dirs.push_back(dir);
	}
	else
	{
		m.turn = turn;
		m.from = unit->getPosition();
		m.kr = kr;
		m.dirs.assign(1, dir);
	}
}
void blockedStepDecide(SavedBattleGame *save, BattleUnit *unit)
{
	if (!betterAi().ai3)
	{
		return;
	}
	const auto it = blockedSteps.find(unit->getId());
	if (it == blockedSteps.end())
	{
		return;
	}
	// another turn, or the unit moved, or what its side knows changed: the memory is dropped
	const BlockedSteps &m = it->second;
	if (m.turn != unitTurnOf(save) || m.from != unit->getPosition() || knownRevision(save, unit) != m.kr)
	{
		blockedSteps.erase(it);
	}
}
void blockedStepPlan(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action)
{
	if (!betterAi().ai3)
	{
		return;
	}
	const auto it = blockedSteps.find(unit->getId());
	if (it == blockedSteps.end())
	{
		return;
	}
	// blockedStepDecide checked this decision's turn, tile and revision; nothing moved since
	Pathfinding *pf = save->getPathfinding();
	const int first = pf->getStartDirection();
	const std::vector<int> &dirs = it->second.dirs;
	if (first == -1 || std::find(dirs.begin(), dirs.end(), first) == dirs.end())
	{
		return;
	}
	pf->setBannedFirst(dirs);
	pf->calculate(action.actor, action.target, BAM_NORMAL);
	pf->setBannedFirst({});
	if (pf->getStartDirection() == -1)
	{
		// the walk the old code took here was stopped at once and counted an abort; the unit decides the same again with
		// nothing changed, and only the abort cap (AIModule::think, 200) ends that - without it the turn never ends
		unit->increaseAIWalkAbortCounter();
	}
}
void sideEnds(SavedBattleGame *) {}
void turnStage(SavedBattleGame *, const char *) {}
void logCasualty(SavedBattleGame *, const BattleUnit *, const BattleUnit *, const std::string &, bool, int, bool) {}
void event(SavedBattleGame *, const char *, const BattleUnit *, const Position &) {}
void medikitBefore(const BattleUnit *, int) {}
void medikitAfter(const BattleUnit *, int, int) {}
int hypoLos() { return 0; }
bool hypoForceOld() { return false; }
void hypoNote(const BattleUnit *, const BattleUnit *, const Position &, bool, bool, bool, bool) {}
void hypoBegin(const BattleUnit *, const char *, int) {}
void hypoEnd(const BattleUnit *, const char *, bool, const Position &, int) {}
void hypoAmbushNode(const Position &, bool) {}
void hypoPre(const Position &, int) {}
void hypoScale(const Position &, int, int) {}
HypoTag::HypoTag(const char *) : prev(nullptr) {}
HypoTag::~HypoTag() {}
HypoOld::HypoOld() : prev(false) {}
HypoOld::~HypoOld() {}
int fairKnowledge() { return 0; }
bool fairFor(int side) { return foeR2() && side == FACTION_HOSTILE; }
void fairNote(const BattleUnit *, const BattleUnit *, const char *, int, const Position &, const Position &) {}
void fairDecision(SavedBattleGame *, const BattleUnit *, const BattleAction &) {}
void fairProbe(const BattleUnit *, const BattleUnit *, const Position &, const BattleUnit *) {}
void fairSaveCheck(SavedBattleGame *) {}
void fairWrite(const SavedBattleGame *, const BattleUnit *, int, const char *, const int *, const int *, const BattleUnit *, int, int, const char *) {}
void fairDeny(const SavedBattleGame *, const BattleUnit *, int, const char *, const int *, bool, const BattleUnit *, int, int) {}
void fairGeo(int, const BattleUnit *) {}
void fairSel(const BattleUnit *, const BattleUnit *, const char *, int, int, int, const char *, const Position &) {}
void fairPick(const BattleUnit *, const BattleUnit *, const char *, int, const char *, int) {}
bool meleeFirepointApproach() { return betterAi().ai3; }

#else

namespace
{

/// AI3 in the game (BetterAI with its AI3 row, Options::oxceBetterAiAi3, or OXCE_AI3_PLAY): the bench switches the shipped AI plays with - the accepted
/// AI2 base h9c plus AI3 A (LEEROY_TU_FIX) and F (BOT_SPECIAL, BOT_WP_MELEE). Built in, not read from the environment.
struct ProfileFlag { const char *name; const char *value; };
const ProfileFlag AI3_PROFILE[] = {
	{ "OXCE_AI_AMBUSH_MEMO", "1" }, { "OXCE_AI_BLOCKED_STEP", "1" }, { "OXCE_AI_EFFICACY_NO_DIFF", "1" },
	{ "OXCE_AI_ESCAPE_REACH_FIRST", "1" }, { "OXCE_AI_FAIR_KNOWLEDGE", "1" }, { "OXCE_AI_HYPO_LOS", "1" },
	{ "OXCE_AI_LEEROY_STALE_FIX", "1" }, { "OXCE_AI_LIGHTSKIP", "1" }, { "OXCE_AI_MELEE_FIREPOINT_APPROACH", "1" },
	{ "OXCE_AI_PATROL_STUN_PREFIX", "1" }, { "OXCE_AI_RESERVE_AFFORDABLE", "2" }, { "OXCE_AI_SNIPER_AOE_EFFICACY", "2" },
	{ "OXCE_AI_STALE_EXACT", "1" }, { "OXCE_AI_STALE_PATROL_NODE", "1" }, { "OXCE_AI_WALKFOV_SKIP", "1" },
	{ "OXCE_AI_ZERO_EFFECT", "3" }, { "OXCE_AI_ZERO_HONEST", "2" },
	{ "OXCE_AI_LEEROY_TU_FIX", "1" }, { "OXCE_AI_BOT_SPECIAL", "1" }, { "OXCE_AI_BOT_WP_MELEE", "1" },
};
/// What the game mode still reads from the environment: the record and its probes (they write logs, not decisions), and
/// the player bot with its own switches (it plays only when OXCE_AI_BOT is set). Every other OXCE_AI_* switch - the
/// rejected experiments and the smarter enemy (TACTICS) among them - keeps its built-in default in the game.
const char *const AI3_ENV_OK[] = {
	"OXCE_AI_RECORD", "OXCE_AI_RECORD_PATH", "OXCE_AI_RECORD_REUSE", "OXCE_AI_TRACE_DECISION", "OXCE_AI_MEDIPROBE",
	"OXCE_AI_BLAST_PROBE", "OXCE_AI_FAIR_SAVECHECK", "OXCE_AI_PATHPROF", "OXCE_AI_AMBUSHPROF", "OXCE_AI_ESCAPEPROF",
	"OXCE_AI_WALKFOVPROF", "OXCE_AI_SEED", "OXCE_AI_PROBE_SAVE", "OXCE_AI_PROBE_TURNS",
	"OXCE_AI_BOT", "OXCE_AI_CAREFUL", "OXCE_AI_EVAL", "OXCE_AI_EVAL_RISK", "OXCE_AI_EVAL_COVER", "OXCE_AI_EVAL_COVERTU",
	"OXCE_AI_EVAL_WALK", "OXCE_AI_ARMS", "OXCE_AI_WATCH", "OXCE_AI_HALF", "OXCE_AI_GAP", "OXCE_AI_REVIVE", "OXCE_AI_TURRET",
	"OXCE_AI_FLEE", "OXCE_AI_ACTIONS",
};

bool rawOn(const char *name)
{
	const char *s = getenv(name);
	return s && *s && *s != '0';
}

/// The value of a bench switch: under the harness and with AI3 off - the environment, as before; in the game mode - the
/// built-in profile, the environment for AI3_ENV_OK, nothing for any other OXCE_AI_* switch.
const char *ai3Env(const char *name)
{
	if (harness() || !play())
	{
		return getenv(name);
	}
	for (const auto &f : AI3_PROFILE)
	{
		if (strcmp(f.name, name) == 0)
			return f.value;
	}
	for (const char *n : AI3_ENV_OK)
	{
		if (strcmp(n, name) == 0)
			return getenv(name);
	}
	return strncmp(name, "OXCE_AI_", 8) == 0 ? nullptr : getenv(name);
}

bool envOn(const char *name)
{
	const char *s = ai3Env(name);
	return s && *s && *s != '0';
}

/// Lighting recalculations on a unit's step - done and skipped (lightSkip), for the [AILIGHT] line of the result.
int lightRecalc = 0, lightSkipped = 0;

/// The panic-handled state last logged (panicState), and the projectiles by accuracy divider (shotDivider):
/// [shooter faction][turn 1, later][divider 100, other].
int panicTurn = -1, panicSide = -1, panicValue = -1;
int panicShots[3][2][2] = {};

/// The walk postPathProcedures is finishing (postWalkBegin), the unit whose post-walk melee is pending (postWalkMelee),
/// and the counts of the [AIPOSTWALK] result line: [player faction, other][PW_*].
struct PostWalk
{
	int unit = -1, finalFacing = -1, want = -1, dir0 = -1;
	bool ai = false, finalAction = false, charge = false, inRange = false, hide = false, resel0 = true;
};
PostWalk postWalkNow;
int postWalkMeleeUnit = -1;
enum { PW_WALKS, PW_FA_REQ, PW_FA_EXEC, PW_TURN_REQ, PW_TURN_EXEC, PW_MELEE_REQ, PW_MELEE_PUSH, PW_MELEE_BEGUN, PW_HIDE_REQ,
	PW_HIDE_EXEC, PW_N };
int postWalkCount[2][PW_N] = {};

/// COUNTER_FIX: the unit whose decision last raised the AI action counter (its id, turn and side).
int counterUnit = -1, counterTurn = -1, counterSide = -1;

/// P0-D SECOND_PASS: where the side's turn traversal began - the index of the first unit handleAI got in that turn.
const SavedBattleGame *passStartSave = nullptr;
int passStartTurn = -1, passStartSide = -1, passStartIdx = 0;

/// Does the AI play the player's side too (OXCE_AI_BOT)?
bool bot()
{
	static const bool on = active() && envOn("OXCE_AI_BOT");
	return on;
}

/// AI turns to play before quitting (OXCE_AI_PROBE_TURNS, default 1; for the bot the turn cap, default 60).
int turnsWanted()
{
	const char *s = getenv("OXCE_AI_PROBE_TURNS");
	const int n = s ? atoi(s) : 0;
	return n > 0 ? n : (bot() ? 60 : 1);
}

enum Phase { WAIT_PLAYER, AI_PLAYING, FINISHED };
Phase phase = WAIT_PLAYER;
int turnsPlayed = 0;
int turnAtEnd = 0;
int aiStartLogged = -1;
int playerStartLogged = -1;
Uint32 startTicks = 0, startVirtual = 0;
bool started = false;
/// health of every unit when the probe started: the battle may begin with soldiers already hurt
std::map<int, int> startHealth;
/// decisions per side: [side][0] moves, [side][1] attacks (shots, throws, melee)
int decided[3][2] = {};
/// uses of the tactical rules: "h.cover", "p.pullback"...
std::map<std::string, int> tallies;
/// REPEATED_BLOCKED_STEP (passive): each unit's last stop at a unit - turn, the tile it stood on (and still must stand
/// on), knownRevision then; its next decisions there this turn record kr.dec and walk.first
struct StopMem { int turn = -1; Position from; unsigned long long kr = 0; };
std::map<int, StopMem> stopMem;
/// REPEATED_BLOCKED_STEP_V1 (OXCE_AI_BLOCKED_STEP): per unit, the steps that stopped at a unit from one tile in one unit-turn
/// at one knownRevision; the counts of the battle per side, and the steps suppressed per unit-turn
struct BlockedSteps { int turn = -1; Position from; unsigned long long kr = 0; std::vector<int> dirs; };
std::map<int, BlockedSteps> blockedSteps;
struct BlockedStepCount { int recorded = 0, suppressed = 0, rerouted = 0, noPath = 0, invRevision = 0, invTurn = 0; std::map<std::string, int> bySource; };
BlockedStepCount blockedCount[3];
std::map<std::pair<int, int>, std::vector<int>> blockedPerTurn;
/// the source of each unit's last decision as the record took it ("?" without the record)
std::map<int, std::string> decisionSource;
/// the decision record's reason trail (defined with the record below)
void addTrail(const BattleUnit *unit, const char *what);
/// is the decision record on (defined with the record below)
bool record();
/// did the faction last see an enemy on this tile (defined with the sightings below)
bool lastSeenAt(int faction, const Position &pos);
/// the decision record at a new side's turn and at the end of the battle (defined with the record below)
void recordTurn(SavedBattleGame *save);
void recordEnd(SavedBattleGame *save);
/// the pathfinding profile's totals and call sites at the end of the battle (defined with the profile below)
void pathReport();
/// the record's reuse of the think's reach and the ambush profile, their totals at the end of the battle (defined below)
void reachReport();
void ambushReport();
/// the escape audit's totals at the end of the battle (defined with the ambush profile below)
void escapeReport();
/// the FOV-on-step audit's totals at the end of the battle (defined with the escape audit below)
void walkFovReport();
void walkFovSkipReport();
/// REPEATED_BLOCKED_STEP_V1's totals at the end of the battle (defined with the rule below)
void blockedStepReport();
/// AI2-G HYPO_LOS: the battle's sums, and a caller's score of a candidate tile (defined at the end)
void hypoReport();
void hypoScore(const char *what, const Position &pos, int score);
void hypoAmbushAccepted();

void logStart(SavedBattleGame *save)
{
	started = true;
	stopMem.clear();
	blockedSteps.clear();
	startTicks = SDL_GetTicks();
	startVirtual = Timer::probeTicks;
	for (const auto *bu : *save->getUnits())
	{
		startHealth[bu->getId()] = bu->getHealth();
	}
	Log(LOG_INFO) << "[AIPROBE] start: turn " << save->getTurn() << ", mission " << save->getMissionType()
		<< (bot() ? ", bot plays the player, turn cap " : ", AI turns to play ") << turnsWanted();
	logState(save, "before");
}

/// The line the statistics are made of: who is left on each side, what it cost the player.
void logResult(SavedBattleGame *save, const char *how)
{
	int pUnits = 0, pDead = 0, pOut = 0, pWounded = 0, pHpLost = 0;
	int hUnits = 0, hDead = 0, hOut = 0;
	for (const auto *bu : *save->getUnits())
	{
		// the battle ends before the last casualty falls: health 0 is dead, stun over health is out
		const bool dead = bu->getStatus() == STATUS_DEAD || bu->getHealth() <= 0;
		const bool out = !dead && (bu->getStatus() == STATUS_UNCONSCIOUS || bu->getStunlevel() >= bu->getHealth());
		if (bu->getOriginalFaction() == FACTION_PLAYER)
		{
			++pUnits;
			auto was = startHealth.find(bu->getId());
			const int lost = (was != startHealth.end() ? was->second : bu->getBaseStats()->health) - std::max(0, bu->getHealth());
			pDead += dead;
			pOut += out;
			pWounded += lost > 0 || bu->getFatalWounds() > 0;
			pHpLost += lost > 0 ? lost : 0;
		}
		else if (bu->getOriginalFaction() == FACTION_HOSTILE)
		{
			++hUnits;
			hDead += dead;
			hOut += out;
		}
	}
	// the engine's own count decides who won: it skips surrendered, psi-captured and over-threshold units
	const BattlescapeTally tally = save->getBattleGame()->tallyUnits();
	std::ostringstream tac;
	for (const auto &t : tallies)
	{
		tac << (tac.tellp() > 0 ? "," : "") << t.first << ":" << t.second;
	}
	Log(LOG_INFO) << "[AIRESULT] how=" << how
		<< " tac=" << (tac.tellp() > 0 ? tac.str() : std::string("-"))
		<< " seed=" << battleSeed()
		<< " livesoldiers=" << tally.liveSoldiers << " livealiens=" << tally.liveAliens << " aborted=" << save->isAborted()
		<< " mission=" << save->getMissionType()
		<< " turn=" << save->getTurn()
		<< " player=" << pUnits << " pdead=" << pDead << " pout=" << pOut << " pwounded=" << pWounded << " phplost=" << pHpLost
		<< " hostile=" << hUnits << " hdead=" << hDead << " hout=" << hOut << " hleft=" << (hUnits - hDead - hOut)
		<< " pmoves=" << decided[FACTION_PLAYER][0] << " pattacks=" << decided[FACTION_PLAYER][1]
		<< " hmoves=" << decided[FACTION_HOSTILE][0] << " hattacks=" << decided[FACTION_HOSTILE][1]
		<< " ms=" << (SDL_GetTicks() - startTicks) << " vms=" << (Timer::probeTicks - startVirtual);
	// the knowledge armor rule (option oxceKnowledgeArmor): how many hits of the run each case changed
	Log(LOG_INFO) << "[AIKNOWARMOR] on=" << (Options::oxceKnowledgeArmor ? 1 : 0) << " known=" << KnowledgeArmor::counts.known
		<< " unknown=" << KnowledgeArmor::counts.unknown << " mirror=" << KnowledgeArmor::counts.mirror;
	// the light of the run (OXCE_AI_LIGHTSKIP): did the walks go through the skip, was anybody lit, how dark was the map
	int litHostile = 0, litNow = 0;
	for (const auto *bu : *save->getUnits())
	{
		litHostile += bu->getOriginalFaction() == FACTION_HOSTILE && bu->getArmor()->getPersonalLightHostile() > 0;
		litNow += save->getTileEngine()->unitLightPower(bu) > 0;
	}
	const char *ls = ai3Env("OXCE_AI_LIGHTSKIP");
	Log(LOG_INFO) << "[AILIGHT] lightskip=" << (ls ? ls : "-")
		<< " lighting_recalc_count=" << lightRecalc << " lighting_skipped_count=" << lightSkipped
		<< " units_with_personalLightHostile=" << litHostile << " units_lit_now=" << litNow
		<< " shade=" << save->getGlobalShade();
	// the accuracy divider of the run's projectiles (PANIC_TURN_FIX): 200 means the panic-handled state was false
	Log(LOG_INFO) << "[AIPANIC] result fix=" << panicTurnFix()
		<< " p_t1_100=" << panicShots[0][0][0] << " p_t1_200=" << panicShots[0][0][1]
		<< " p_t2_100=" << panicShots[0][1][0] << " p_t2_200=" << panicShots[0][1][1]
		<< " h_t1_100=" << panicShots[1][0][0] << " h_t1_200=" << panicShots[1][0][1]
		<< " h_t2_100=" << panicShots[1][1][0] << " h_t2_200=" << panicShots[1][1][1]
		<< " n_t2_100=" << panicShots[2][1][0] << " n_t2_200=" << panicShots[2][1][1];
	// what the walks' decisions asked of postPathProcedures and what it did (POSTWALK_FIX): p - player faction, h - other
	{
		static const char *names[PW_N] = { "walks", "fa_req", "fa_exec", "turn_req", "turn_exec", "melee_req", "melee_push",
			"melee_begun", "hide_req", "hide_exec" };
		std::ostringstream line;
		line << "[AIPOSTWALK] result fix=" << postWalkFix();
		for (int s = 0; s < 2; ++s)
		{
			for (int k = 0; k < PW_N; ++k)
			{
				line << " " << (s ? "h_" : "p_") << names[k] << "=" << postWalkCount[s][k];
			}
		}
		Log(LOG_INFO) << line.str();
	}
	pathReport();
	reachReport();
	ambushReport();
	escapeReport();
	walkFovReport();
	walkFovSkipReport();
	blockedStepReport();
	hypoReport();
}

}

bool harness()
{
	static const bool on = rawOn("OXCE_AI_PROBE");
	return on;
}

bool play()
{
	static const bool on = !harness() && ((Options::oxceBetterAi && Options::oxceBetterAiAi3) || rawOn("OXCE_AI3_PLAY"));
	return on;
}

bool active()
{
	static const bool on = harness() || play();
	return on;
}

bool autoClose()
{
	static const bool on = harness() || (play() && bot());
	return on;
}

bool fast()
{
	// the play mode draws and plays sound like any game
	static const bool on = harness() && envOn("OXCE_AI_FAST");
	return on;
}

bool hdPace()
{
	static const bool on = !harness() || envOn("OXCE_AI_HDPACE");
	return on;
}

bool lightSkip(const TileEngine *terrain, const BattleUnit *unit)
{
	static const bool on = active() && envOn("OXCE_AI_LIGHTSKIP");
	if (on && terrain->unitLightPower(unit) == 0)
	{
		++lightSkipped;
		return true;
	}
	++lightRecalc;
	return false;
}

bool botTurn(const SavedBattleGame *save)
{
	return bot() && save->getSide() == FACTION_PLAYER;
}

bool panicTurnFix()
{
	static const bool on = bot(); // clean1: P0-A always in the bench
	return on;
}

void panicState(SavedBattleGame *save, bool handled)
{
	if (!active() || (save->getTurn() == panicTurn && (int)save->getSide() == panicSide && (int)handled == panicValue))
	{
		return;
	}
	panicTurn = save->getTurn();
	panicSide = (int)save->getSide();
	panicValue = (int)handled;
	Log(LOG_INFO) << "[AIPANIC] turn=" << panicTurn << " side=" << panicSide << " handled=" << panicValue
		<< " fix=" << panicTurnFix();
}

void shotDivider(SavedBattleGame *save, const BattleUnit *shooter, double divider)
{
	if (!active() || !shooter)
	{
		return;
	}
	const int faction = std::min(std::max((int)shooter->getFaction(), 0), 2);
	++panicShots[faction][save->getTurn() > 1][divider != 100.0];
}

bool tactics(const BattleUnit *unit)
{
	static const bool on = active() && envOn("OXCE_AI_TACTICS");
	return on && unit->getFaction() == FACTION_HOSTILE;
}

bool careful(const BattleUnit *unit)
{
	static const bool on = bot() && envOn("OXCE_AI_CAREFUL");
	return on && unit->getFaction() == FACTION_PLAYER;
}

bool evalFire(const BattleUnit *unit)
{
	static const bool on = envOn("OXCE_AI_EVAL");
	return on && careful(unit);
}

bool pickUp(const BattleUnit *unit)
{
	static const bool on = envOn("OXCE_AI_ARMS");
	return on && careful(unit);
}

double param(const char *name, double def)
{
	const char *s = ai3Env(name);
	return s && *s ? atof(s) : def;
}

void tally(const BattleUnit *unit, const char *rule)
{
	++tallies[std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + rule];
	addTrail(unit, rule);
}

void note(const BattleUnit *unit, const char *what)
{
	addTrail(unit, what);
}

void walkStop(const BattleUnit *unit, const char *reason, const Position &to, int dir, int bam, int stepTu, int stepEnergy, int blocker,
	SavedBattleGame *save)
{
	if (!record())
		return;
	const Position from = unit->getPosition();
	const AIModule *ai = unit->getAIModule();
	std::ostringstream s;
	s << "walk.stop." << reason << " " << from.x << "," << from.y << "," << from.z << ">" << to.x << "," << to.y << "," << to.z
		<< " d" << dir << " bam" << bam << " mt" << (int)unit->getMovementType() << " sz" << unit->getArmor()->getSize()
		<< " tu" << unit->getTimeUnits() << "/" << stepTu << " en" << unit->getEnergy() << "/" << stepEnergy
		<< " rs" << (ai ? (int)const_cast<AIModule *>(ai)->getReserveMode() : -1) << " bu" << blocker;
	if (save)
	{
		const unsigned long long kr = knownRevision(save, unit);
		s << " kr" << std::hex << kr << std::dec;
		stopMem[unit->getId()] = { save->getTurn(), from, kr };
	}
	addTrail(unit, s.str().c_str());
}

long long battleSeed()
{
	static const long long seed = [] { const char *s = getenv("OXCE_AI_SEED"); return active() && s && *s ? atoll(s) : -1LL; }();
	return seed;
}

void battleOver(BattlescapeState *state, SavedBattleGame *save, bool abort)
{
	if (!active() || phase == FINISHED)
	{
		return;
	}
	if (!started)
	{
		logStart(save);
	}
	recordEnd(save);
	logState(save, "end");
	logResult(save, abort ? "abort" : "over");
	phase = FINISHED;
	if (play())
	{
		return; // the game goes on to the debriefing
	}
	state->getGame()->quit();
}

void think(BattlescapeState *state, SavedBattleGame *save)
{
	if (!active() || phase == FINISHED)
	{
		return;
	}
	// the camera's floor: picture only - the gentle on/off check counts it for coverage and never compares it
	static int viewLevel = -1;
	const int view = state->getMap()->getCamera()->getViewLevel();
	if (view != viewLevel)
	{
		if (viewLevel >= 0)
		{
			event(save, "view", save->getSelectedUnit(), Position(viewLevel, view, 0)); // pos = (from, to, 0)
		}
		viewLevel = view;
	}
	recordTurn(save);
	if (play())
	{
		if (!started)
		{
			logStart(save);
		}
		if (save->getSide() == FACTION_HOSTILE && aiStartLogged != save->getTurn())
		{
			aiStartLogged = save->getTurn();
			logState(save, "aistart");
		}
		// OXCE_AI3_QUIT_TURN=<n>: a headless check leaves on that turn (the log shows the battle so far); never set in play
		static const int quitTurn = [] { const char *s = getenv("OXCE_AI3_QUIT_TURN"); return s ? atoi(s) : 0; }();
		if (quitTurn > 0 && save->getTurn() > quitTurn && save->getSide() == FACTION_PLAYER)
		{
			recordEnd(save);
			logState(save, "end");
			logResult(save, "timeout");
			phase = FINISHED;
			state->getGame()->quit();
		}
		return;
	}
	if (bot())
	{
		// both sides are the AI's: watch, log the start of each hostile turn, stop at the turn cap
		if (!started)
		{
			logStart(save);
		}
		if (save->getSide() == FACTION_HOSTILE && aiStartLogged != save->getTurn())
		{
			aiStartLogged = save->getTurn();
			logState(save, "aistart");
		}
		// and of each player turn: a tile's outcome is the next snapshot after the other side has moved
		if (save->getSide() == FACTION_PLAYER && playerStartLogged != save->getTurn() && save->getTurn() > 1)
		{
			playerStartLogged = save->getTurn();
			logState(save, "pstart");
		}
		if (save->getTurn() > turnsWanted())
		{
			recordEnd(save);
			logState(save, "end");
			logResult(save, "timeout");
			phase = FINISHED;
			state->getGame()->quit();
		}
		return;
	}
	BattlescapeGame *bg = state->getBattleGame();
	// the player's turn, nothing moving: either the first one after loading or the one the AI handed back
	const bool playerReady = save->getSide() == FACTION_PLAYER && !bg->isBusy() && state->allowButtons();
	if (phase == WAIT_PLAYER && playerReady)
	{
		if (!started)
		{
			logStart(save);
		}
		turnAtEnd = save->getTurn();
		phase = AI_PLAYING;
		bg->requestEndTurn(false);
	}
	else if (phase == AI_PLAYING && save->getSide() == FACTION_HOSTILE && aiStartLogged != save->getTurn())
	{
		// who the AI side really sees as its turn begins: the blindness test needs the moved units unseen in both runs
		aiStartLogged = save->getTurn();
		logState(save, "aistart");
	}
	else if (phase == AI_PLAYING && playerReady && save->getTurn() > turnAtEnd)
	{
		++turnsPlayed;
		if (turnsPlayed < turnsWanted())
		{
			phase = WAIT_PLAYER;
			return;
		}
		logState(save, "after");
		// OXCE_AI_PROBE_SAVE=<file>: the battle as the AI left it, on the player's turn - a fixture for the next probes
		const char *saveAs = getenv("OXCE_AI_PROBE_SAVE");
		if (saveAs && *saveAs)
		{
			state->getGame()->getSavedGame()->save(saveAs, state->getGame()->getMod());
			Log(LOG_INFO) << "[AIPROBE] saved: " << saveAs;
		}
		Log(LOG_INFO) << "[AIPROBE] done: " << turnsPlayed << " AI turn(s), " << (SDL_GetTicks() - startTicks)
			<< " ms real, " << (Timer::probeTicks - startVirtual) << " ms virtual";
		phase = FINISHED;
		state->getGame()->quit();
	}
}

/// FNV-1a over whole numbers: the fingerprint of the battle state before a decision (docs/research/ai-arena-v2-plan.md, 3.1).
struct StateHash
{
	uint64_t h = 1469598103934665603ULL;
	void add(long long v)
	{
		for (int i = 0; i < 8; ++i)
		{
			h = (h ^ (uint64_t)((v >> (i * 8)) & 0xff)) * 1099511628211ULL;
		}
	}
	void text(const std::string &s)
	{
		for (char c : s)
		{
			add(c);
		}
	}
};

/// One item by what it is, not by getId(): item ids differ between runs of one battle (the items are made in the order of
/// a map keyed by rule pointers, R-025) while every decision stays the same (det23a/det23b, 22 of 22).
static uint64_t itemHash(const BattleItem *it, long long where)
{
	StateHash h;
	h.add(where);
	h.text(it->getRules()->getType());
	h.text(it->getSlot() ? it->getSlot()->getId() : std::string("-"));
	h.add(it->getAmmoQuantity());
	h.add(it->getFuseTimer());
	const BattleItem *ammo = it->getAmmoForSlot(0);
	h.text(ammo && ammo != it ? ammo->getRules()->getType() : std::string("-"));
	h.add(ammo && ammo != it ? ammo->getAmmoQuantity() : 0);
	return h.h;
}

/// Two runs of one battle diverge at the first decision whose fingerprints differ: units (place, facing, TU, health, stun,
/// morale, energy, fire, status, faction, who they see; the engine's state queue), items (what lies where, in any order),
/// the order of items in each inventory, map (tile parts, doors, fire, smoke) and the random generator's state - five parts,
/// to see at once which one it was. Items and their order apart: the order of one inventory can differ between runs.
static void stateHash(SavedBattleGame *save, uint64_t &units, uint64_t &items, uint64_t &order, uint64_t &map, uint64_t &rng)
{
	StateHash u, o, m;
	uint64_t itemSum = 0;
	for (auto *bu : *save->getUnits())
	{
		u.add(bu->getId());
		u.add(bu->getPosition().x); u.add(bu->getPosition().y); u.add(bu->getPosition().z);
		u.add(bu->getDirection()); u.add(bu->getTimeUnits()); u.add(bu->getHealth()); u.add(bu->getStunlevel());
		u.add(bu->getMorale()); u.add(bu->getEnergy()); u.add(bu->getFire()); u.add((int)bu->getStatus()); u.add((int)bu->getFaction());
		for (const auto *seen : *bu->getVisibleUnits())
		{
			u.add(seen->getId());
		}
		for (const auto *it : *bu->getInventory())
		{
			const uint64_t h = itemHash(it, bu->getId());
			itemSum += h;
			o.add((long long)h);
		}
	}
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *tile = save->getTile(i);
		for (int part = O_FLOOR; part < O_MAX; ++part)
		{
			int id = -1, set = -1;
			tile->getMapData(&id, &set, (TilePart)part);
			m.add(id * 256 + set);
			m.add(tile->isUfoDoorOpen((TilePart)part) ? 1 : 0);
		}
		m.add(tile->getFire()); m.add(tile->getSmoke());
		for (const auto *it : *tile->getInventory())
		{
			const uint64_t h = itemHash(it, -1 - i);
			itemSum += h;
			o.add((long long)h);
		}
	}
	// the engine's own state goes with the units: the same world with another queue of battle states moves on differently
	if (const BattlescapeGame *game = save->getBattleGame())
	{
		u.add(game->getAIActionCounter());
		for (const auto *state : game->getStates())
		{
			for (const char *c = typeid(*state).name(); *c; ++c)
			{
				u.add(*c);
			}
		}
	}
	u.add((int)save->getSide());
	units = u.h;
	items = itemSum;
	order = o.h;
	map = m.h;
	rng = RNG::getSeed();
}

uint64_t rngBefore = 0, aiBefore = 0;

namespace
{

/// Which bench behaviour made the record (docs/AI_DECISION_RECORD.md): a dataset never mixes generations. base_v2 is
/// build-ai28 and later - the battle's items in the mod's order (docs/research/ai-arena-v2-plan.md, "Поколения базы").
/// Change it with any change of how the bench plays; the OXCE_AI_* switches of a run go into "cfg" apart.
const char *const ENGINE_GEN = "base_v2";

/// A rule of the AI module that filled a slot: the slot is taken from later, maybe by a later decision.
struct Proposal
{
	char slot = 0;
	std::string src;
	int score = INT_MIN;
	int type = 0;
	Position to;
	std::string weapon;
	int rec = -1;
};

/// hp, stun, whether down, faction: every unit as a decision begins, to see what its action did
struct Snapshot { int hp, stun; bool down; int faction; };

bool isDown(const BattleUnit *bu)
{
	return bu->getStatus() == STATUS_DEAD || bu->getHealth() <= 0 || bu->getStatus() == STATUS_UNCONSCIOUS
		|| bu->getStunlevel() >= bu->getHealth();
}

/// The decision record (OXCE_AI_RECORD, plan V2 step 2): the candidates of the unit about to think, and what it thought.
struct Pending
{
	int unit = -1;
	AiCandidates::Set set;
	bool rngTouched = false;
	/// the unit as it starts to think (thinking may spend: a grenade is primed in think)
	Position pos;
	int dir = 0, tu = 0, hp = 0, stun = 0, morale = 0;
	bool kneel = false;
	/// the set has no moves yet: they come from the think's own findReachable (reachWanted / reachTaken), or after the think
	bool wantReach = false;
	int energy = 0;
	std::map<int, Snapshot> units;
	std::vector<Proposal> proposals;
	std::vector<std::string> trail;
	std::vector<std::string> odds;
	char slot = 0;
	bool trace = false;
	std::map<std::string, std::vector<std::string>> traced;
	/// REPEATED_BLOCKED_STEP: the unit stands where it was stopped this turn - knownRevision as it starts to think
	bool krWatch = false;
	unsigned long long krDec = 0;
};
Pending pending;

/// EXPOSURE_END_TURN_V1 (OXCE_AI_EXPOSURE_PROBE, forensic): what the decision knew, kept until its action is over -
/// then [AIEXPO] counts the known enemies on the end cell and on the cells of the same reach that keep the action's meaning.
struct Expo
{
	bool on = false;
	/// F firepoint, M melee walk, P patrol, A ambush, E escape, O other walk, S shot, H melee hit, X other (expoClass)
	char cls = 'X';
	std::string src;
	int type = 0;
	/// the action's target unit (firepoint, melee, shot; -1 none) and the walk's target tile
	int tgt = -1;
	Position goal, pos0;
	/// time units as it decided, the follow-up attack's cost (-1 unknown)
	int tu0 = 0, cost = -1;
	bool haveTu = false;
	std::vector<std::pair<Position, int>> moves;
	/// hostile units it knew of as it decided (AiCandidates' rule), of them seen by its side now
	std::vector<int> known;
	int now = 0;
};

/// The action of the last decision until it is over: the next decision, the end of the side's turn or of the battle.
struct Exec
{
	int rec = -1, unit = -1, side = -1, turn = 0;
	int tu = 0;
	int walk = -1;
	/// the walk goes to an item (findItem / findBotWeapon replaced the decision's action): "item":1 in [AIEXEC] and [AIPATROL]
	bool item = false;
	std::map<int, Snapshot> units;
	std::vector<std::string> trail;
	/// a patrol walk to its node, followed by [AIPATROL] (OXCE_AI_RECORD_PATH): the node, the move type, the tiles in reach
	bool patrol = false;
	Position target;
	int bam = 0;
	std::vector<std::pair<Position, int>> reach;
	/// enemies it knows of (AiCandidates' rule), sees itself, has a shot at with a line of fire (any / within its TU)
	int known = 0, seen = 0, lof = 0, lofTu = 0;
	/// REPEATED_BLOCKED_STEP: record the walk's first step (walk.first)
	bool krWatch = false;
	Expo expo;
};
Exec exec;

/// Each unit that decided in its side's turn: first and last record, and how it was when its last action was over;
/// written when the side's next turn begins - what the enemy's turn did to it.
struct After { int first = -1, last = -1, n = 0, turn = 0, hp = 0, stun = 0; };
std::map<int, After> afterOf[3];
int seenSide = -1, seenTurn = -1;

/// per unit, per slot: the last rule that filled it
std::map<int, std::map<char, Proposal>> slotOf;
/// move and action lists already written in this battle: a list is stored once, the records refer to it by its hash
std::set<uint64_t> movesWritten, actsWritten;
/// the decision's number in the battle, and the order in which units first decide within one side's turn
int recordNo = 0;
int orderTurn = -1, orderSide = -1;
std::map<int, int> orderOf;
bool headWritten = false;

bool record()
{
	static const bool on = active() && envOn("OXCE_AI_RECORD");
	// the battle is over (turn cap): a decision taken later in the same frame has no execution to follow
	return on && phase != FINISHED;
}

/// ESCAPE_DEATH_ATTRIBUTION probe (OXCE_AI_ATTRIB_PROBE, with the record): energy, smoke and fire in [AISTATE], every unit an
/// action changed in [AIEXEC] "hits", and what the turn's start did to each unit, stage by stage ([AITURNFX]). Reads only.
bool attrib()
{
	static const bool on = envOn("OXCE_AI_ATTRIB_PROBE");
	return on && record();
}

/// The record takes the think's reach (OXCE_AI_RECORD_REUSE, on unless set to 0).
bool reachReuse()
{
	static const bool on = []
	{
		const char *s = getenv("OXCE_AI_RECORD_REUSE");
		return !(s && *s == '0');
	}();
	return on;
}
/// Decisions whose moves came from the think (taken), whose the record asked for itself before the think because the think
/// might spend first (own), whose came from the record's own ask after the think (fallback), and how many asks of the thinking
/// unit came at other time units or energy than it started with (tudiff); the fallback asks' time.
int reachTakenN = 0, reachOwnN = 0, reachFallbackN = 0, reachTuDiffN = 0;
/// Why the record asked itself before the think: the freeze workaround, a reload, the medikit check (spendsBeforeThink).
int reachOwnAbortN = 0, reachOwnReloadN = 0, reachOwnMedikitN = 0;
long long reachFallbackNs = 0;

void reachReport()
{
	if (!record())
	{
		return;
	}
	Log(LOG_INFO) << "[AIREUSE] reuse=" << (reachReuse() ? 1 : 0) << " taken=" << reachTakenN << " own=" << reachOwnN << " abort=" << reachOwnAbortN
		<< " reload=" << reachOwnReloadN << " medikit=" << reachOwnMedikitN << " fallback=" << reachFallbackN
		<< " tudiff=" << reachTuDiffN << " fallback_us=" << reachFallbackNs / 1000;
}

/// May BattleUnit::think spend time units before the AI asks for its reach? AIModule::think clears the time units after 200
/// aborted walks (1); BattleUnit::think reloads a hand weapon short of ammo when the inventory holds a clip for its empty slot
/// (BattleUnit::reloadAmmo, 2) and once a turn runs the medikit check, whose gates before the dice are the unit's wounds, stun
/// and energy and a medikit it may use on itself now (AIModule::medikit_think steps 2 and 3; 3). The record asked for its
/// reach before all that, so on such a decision it keeps asking itself: the think's reach would be another one. Mirrors the
/// gates, never the dice: says yes whenever it cannot rule the spend out, and only the saving is lost then. 0 - no spend.
int spendsBeforeThink(const SavedBattleGame *save, const BattleUnit *unit)
{
	if (unit->getAIModule() && unit->getAIModule()->getWalkAbortCounter() > 200)
	{
		return 1;
	}
	for (const BattleItem *w : { unit->getRightHandWeapon(), unit->getLeftHandWeapon() })
	{
		if (!w || !w->isWeaponWithAmmo() || w->haveAllAmmo())
		{
			continue;
		}
		for (const auto *bi : *unit->getInventory())
		{
			const int slot = w->getRules()->getSlotForAmmo(bi->getRules());
			if (slot != -1 && !w->getAmmoForSlot(slot))
			{
				return 2;
			}
		}
	}
	if (!unit->isAiMedikitUsed())
	{
		const int stamina = unit->getBaseStats()->stamina;
		const bool heal = unit->getFatalWounds() > 0;
		const bool stim = unit->getStunlevel() > 0 || stamina <= 0 || unit->getEnergy() * 100 / stamina < 40;
		for (const auto *bi : *unit->getInventory())
		{
			const RuleItem *r = bi->getRules();
			if (r->getBattleType() != BT_MEDIKIT || !r->getAllowTargetSelf() || save->getTurn() < r->getAIUseDelay(save->getMod()))
			{
				continue;
			}
			const BattleMediKitType t = r->getMediKitType();
			if ((heal && (t == BMT_HEAL || t == BMT_NORMAL)) || (stim && (t == BMT_STIMULANT || t == BMT_NORMAL)))
			{
				return 3;
			}
		}
	}
	return 0;
}

/// The decision's moves are still wanted after the think: the record asks itself, as it did before the think without reuse.
void reachFallback(SavedBattleGame *save, const BattleUnit *unit)
{
	if (!pending.wantReach || pending.unit != unit->getId())
	{
		return;
	}
	const auto t0 = std::chrono::steady_clock::now();
	AiCandidates::addMoves(save, pending.set, AiCandidates::reach(save, unit));
	pending.wantReach = false;
	++reachFallbackN;
	reachFallbackNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
}

/// OXCE_AI_TRACE_DECISION=12,40: the record numbers whose every scored tile goes to the log ([AITRACE])
bool traced(int rec)
{
	static const std::set<int> wanted = []
	{
		std::set<int> out;
		const char *s = getenv("OXCE_AI_TRACE_DECISION");
		std::istringstream in(s ? s : "");
		std::string item;
		while (std::getline(in, item, ','))
		{
			if (!item.empty())
				out.insert(atoi(item.c_str()));
		}
		return out;
	}();
	return wanted.count(rec) > 0;
}

void addTrail(const BattleUnit *unit, const char *what)
{
	if (!record())
		return;
	if (pending.unit == unit->getId())
		pending.trail.push_back(what);
	else if (exec.unit == unit->getId())
		exec.trail.push_back(what);
}

}

namespace
{

std::string jpos(Position p)
{
	std::ostringstream s;
	s << "[" << p.x << "," << p.y << "," << p.z << "]";
	return s.str();
}

BattleUnit *unitById(SavedBattleGame *save, int id)
{
	for (auto *bu : *save->getUnits())
	{
		if (bu->getId() == id)
			return bu;
	}
	return nullptr;
}

/// Living units of other factions with the unit in their sight now.
int spottedBy(SavedBattleGame *save, const BattleUnit *unit)
{
	int n = 0;
	for (auto *bu : *save->getUnits())
	{
		if (bu->getFaction() != unit->getFaction() && !bu->isOut())
		{
			const auto *vis = bu->getVisibleUnits();
			n += std::find(vis->begin(), vis->end(), unit) != vis->end() ? 1 : 0;
		}
	}
	return n;
}

bool exposure(const BattleUnit *unit)
{
	static const bool on = envOn("OXCE_AI_EXPOSURE_PROBE");
	return on && record() && careful(unit);
}

const char *expoClass(char c)
{
	switch (c)
	{
	case 'F': return "FIREPOINT";
	case 'M': return "MELEE";
	case 'P': return "PATROL";
	case 'A': return "AMBUSH";
	case 'E': return "ESCAPE";
	case 'O': return "OTHER_MOVE";
	case 'S': return "SHOT";
	case 'H': return "MELEE_HIT";
	default: return "OTHER";
	}
}

/// [AIEXPO] (EXPOSURE_END_TURN_V1): the action is over - the end cell against the hostile units the decision knew of, and the
/// cells of the decision's reach that keep the action's meaning: the same shot (a line of fire to the same target from the
/// firepoint's own origin, the attack's cost left, not farther from it than the end + 1), the same melee target (a valid melee
/// tile by it, the attack's cost left), the same patrol node (not farther from it). Per cell, of the known: how many see it
/// (a line of fire within their view sector and distance), have a line of fire on it (from the eye, as getSpottingUnits), can
/// attack it next turn (a firearm with that line, or a melee weapon within their walk: TU / 4 + 1 tiles), can walk to it.
/// Positions are where the known stand (the engine's knowledge the AI uses); no RNG, no sighting update.
void expoWrite(SavedBattleGame *save, BattleUnit *self)
{
	HypoTag hypoTag("expo");
	const Expo &x = exec.expo;
	TileEngine *te = save->getTileEngine();
	const Position at = self->getPosition();
	struct Foe { BattleUnit *u; Position p, eye; bool gun, melee; int walk; };
	std::vector<Foe> foes;
	for (int id : x.known)
	{
		BattleUnit *e = unitById(save, id);
		if (!e || e->isOut() || !e->getTile())
			continue;
		const BattleItem *w = e->getMainHandWeapon();
		Position eye = te->getSightOriginVoxel(e);
		eye.z -= 2;
		foes.push_back({ e, e->getPosition(), eye, w && w->getRules()->getBattleType() == BT_FIREARM,
			e->getUtilityWeapon(BT_MELEE) != nullptr, e->getBaseStats()->tu / 4 + 1 });
	}
	struct Ex { int see = 0, lof = 0, atk = 0, reach = 0, near = -1; };
	auto expose = [&](const Position &p)
	{
		Ex r;
		Tile *tile = save->getTile(p);
		if (!tile)
			return r;
		// a tile the unit does not stand on is checked as if it stood there, as getSpottingUnits does
		BattleUnit *potential = p == at ? nullptr : self;
		for (const auto &f : foes)
		{
			const int d = Position::distance2d(p, f.p);
			r.near = r.near < 0 ? d : std::min(r.near, d);
			bool lof = false;
			if (d <= 20)
			{
				Position origin = f.eye, scan;
				lof = te->canTargetUnit(&origin, tile, &scan, f.u, false, potential);
			}
			const bool walk = d <= f.walk && std::abs(p.z - f.p.z) <= 1;
			r.lof += lof ? 1 : 0;
			r.see += lof && d <= te->getMaxViewDistance() && f.u->checkViewSector(p) ? 1 : 0;
			r.atk += (lof && f.gun) || (walk && f.melee) ? 1 : 0;
			r.reach += walk ? 1 : 0;
		}
		return r;
	};
	BattleUnit *tgt = x.tgt >= 0 ? unitById(save, x.tgt) : nullptr;
	if (tgt && (tgt->isOut() || !tgt->getTile()))
		tgt = nullptr;
	const bool shot = x.cls == 'F' || x.cls == 'S', melee = x.cls == 'M' || x.cls == 'H';
	const int dEnd = tgt ? Position::distance2d(at, tgt->getPosition()) : -1;
	auto meaning = [&](const Position &c, int tu) -> bool
	{
		Tile *tile = save->getTile(c);
		if (!tile)
			return false;
		if ((shot || melee) && (!tgt || (x.cost >= 0 && x.tu0 - tu < x.cost)))
			return false;
		if (shot)
		{
			if (Position::distance2d(c, tgt->getPosition()) > dEnd + 1)
				return false;
			Position origin = c.toVoxel() + Position(8, 8, self->getHeight() + self->getFloatHeight() - tile->getTerrainLevel() - 4), scan;
			return te->canTargetUnit(&origin, tgt->getTile(), &scan, self, false);
		}
		if (melee)
		{
			const Position d = c - tgt->getPosition();
			const int size = self->getArmor()->getSize(), sizeTarget = tgt->getArmor()->getSize();
			if ((!d.x && !d.y) || d.x < -size || d.x > sizeTarget || d.y < -size || d.y > sizeTarget || d.z < -1 || d.z > 1)
				return false;
			return !tile->getDangerous() && te->validMeleeRange(c, te->getDirectionTo(c, tgt->getPosition()), self, tgt, nullptr);
		}
		if (x.cls == 'P')
		{
			return Position::distance2d(c, x.goal) <= Position::distance2d(at, x.goal) && std::abs(c.z - x.goal.z) <= std::abs(at.z - x.goal.z);
		}
		return false;
	};
	std::map<int, int> tuOf;
	for (const auto &m : x.moves)
	{
		tuOf[save->getTileIndex(m.first)] = m.second;
	}
	tuOf[save->getTileIndex(x.pos0)] = 0;
	auto it = tuOf.find(save->getTileIndex(at));
	const bool tuFound = it != tuOf.end();
	const int tuEnd = tuFound ? it->second : std::max(0, x.tu0 - self->getTimeUnits());
	const Ex e = expose(at);
	const bool endOk = meaning(at, tuEnd);

	static const int caps[4] = { 0, 4, 8, 16 };
	struct Tier { int n = 0, lower = 0, zero = 0, lowerLof = 0; bool best = false; Ex b; Position bp; int btu = 0; } tier[4];
	int checked = 0, kept = 0;
	const bool alts = x.haveTu && !foes.empty() && (e.atk || e.lof || e.see) && (shot || melee || x.cls == 'P');
	if (alts)
	{
		for (const auto &c : tuOf)
		{
			const Position p = save->getTileCoords(c.first);
			if (p == at || c.second > tuEnd + caps[3])
				continue;
			++checked;
			if (!meaning(p, c.second))
				continue;
			++kept;
			const Ex a = expose(p);
			for (int t = 0; t < 4; ++t)
			{
				if (c.second > tuEnd + caps[t])
					continue;
				Tier &r = tier[t];
				++r.n;
				r.lower += a.atk < e.atk ? 1 : 0;
				r.zero += a.atk == 0 ? 1 : 0;
				r.lowerLof += a.atk <= e.atk && a.lof < e.lof ? 1 : 0;
				if (!r.best || std::make_tuple(a.atk, a.lof, a.see, c.second) < std::make_tuple(r.b.atk, r.b.lof, r.b.see, r.btu))
				{
					r.best = true;
					r.b = a;
					r.bp = p;
					r.btu = c.second;
				}
			}
		}
	}
	std::ostringstream line;
	line << "[AIEXPO] {\"v\":1,\"rec\":" << exec.rec << ",\"unit\":" << exec.unit << ",\"turn\":" << exec.turn << ",\"cls\":\"" << expoClass(x.cls)
		<< "\",\"src\":\"" << x.src << "\",\"t\":" << x.type << ",\"tgt\":" << x.tgt << ",\"tgtok\":" << (tgt ? 1 : 0)
		<< ",\"goal\":" << jpos(x.goal) << ",\"from\":" << jpos(x.pos0) << ",\"end\":" << jpos(at) << ",\"stop\":" << (x.type == BA_WALK && at != x.goal ? 1 : 0)
		<< ",\"tu0\":" << x.tu0 << ",\"tu_end\":" << self->getTimeUnits() << ",\"tue\":" << tuEnd << ",\"tuf\":" << (tuFound ? 1 : 0)
		<< ",\"cost\":" << x.cost << ",\"dt\":" << dEnd << ",\"known\":" << x.known.size() << ",\"now\":" << x.now << ",\"alive\":" << foes.size()
		<< ",\"e\":[" << e.see << "," << e.lof << "," << e.atk << "," << e.reach << "," << e.near << "],\"endok\":" << (endOk ? 1 : 0)
		<< ",\"havetu\":" << (x.haveTu ? 1 : 0) << ",\"checked\":" << checked << ",\"kept\":" << kept << ",\"alt\":[";
	if (alts)
	{
		for (int t = 0; t < 4; ++t)
		{
			const Tier &r = tier[t];
			line << (t ? "," : "") << "[" << caps[t] << "," << r.n << "," << r.lower << "," << r.zero << "," << r.lowerLof;
			if (r.best)
				line << "," << r.b.see << "," << r.b.lof << "," << r.b.atk << "," << r.b.reach << "," << r.btu << "," << jpos(r.bp);
			line << "]";
		}
	}
	line << "]}";
	Log(LOG_INFO) << line.str();
}

/// The last decision's action is over: what it did ([AIEXEC], joined to [AIREC] by rec).
void flushExec(SavedBattleGame *save)
{
	if (exec.rec < 0)
	{
		return;
	}
	BattleUnit *self = unitById(save, exec.unit);
	int dmg = 0, stunned = 0, downed = 0, fdmg = 0, fdowned = 0, born = 0;
	// OXCE_AI_ATTRIB_PROBE: each unit the action changed, the actor too (reaction fire, the stun cost of the action):
	// [id, hp before, hp after, stun before, stun after, knocked down now, dead now]
	std::ostringstream hits;
	for (const auto *bu : *save->getUnits())
	{
		auto b = exec.units.find(bu->getId());
		if (b == exec.units.end())
		{
			++born; // spawned by the action (a zombie, a split unit)
			continue;
		}
		if (attrib() && (bu->getHealth() != b->second.hp || bu->getStunlevel() != b->second.stun || (!b->second.down && isDown(bu))))
		{
			const bool dead = bu->getStatus() == STATUS_DEAD || bu->getHealth() <= 0;
			hits << (hits.tellp() > 0 ? "," : "") << "[" << bu->getId() << "," << b->second.hp << "," << bu->getHealth() << ","
				<< b->second.stun << "," << bu->getStunlevel() << "," << (!b->second.down && isDown(bu) ? 1 : 0) << "," << (dead ? 1 : 0) << "]";
		}
		if (bu->getId() == exec.unit)
			continue;
		const int lost = std::max(0, b->second.hp - bu->getHealth());
		const int stun = std::max(0, bu->getStunlevel() - b->second.stun);
		const int down = !b->second.down && isDown(bu) ? 1 : 0;
		if (b->second.faction != exec.side)
		{
			dmg += lost; stunned += stun; downed += down;
		}
		else
		{
			fdmg += lost; fdowned += down;
		}
	}
	std::ostringstream trail;
	for (const auto &t : exec.trail)
	{
		trail << (trail.tellp() > 0 ? "," : "") << "\"" << t << "\"";
	}
	std::ostringstream line;
	line << "[AIEXEC] {\"v\":1,\"rec\":" << exec.rec << ",\"unit\":" << exec.unit << ",\"walk\":";
	if (exec.walk < 0) line << "null"; else line << exec.walk;
	if (exec.item) line << ",\"item\":1";
	if (self)
	{
		const auto &b = exec.units[exec.unit];
		int seen = 0;
		for (const auto *v : *self->getVisibleUnits())
		{
			seen += v->getFaction() != self->getFaction() && !v->isOut() ? 1 : 0;
		}
		line << ",\"pos\":" << jpos(self->getPosition()) << ",\"dir\":" << self->getDirection() << ",\"tu\":" << self->getTimeUnits()
			<< ",\"spent\":" << (exec.tu - self->getTimeUnits()) << ",\"kneel\":" << (self->isKneeled() ? 1 : 0)
			<< ",\"hp\":" << self->getHealth() << ",\"hp_lost\":" << std::max(0, b.hp - self->getHealth())
			<< ",\"stun\":" << self->getStunlevel() << ",\"down\":" << (isDown(self) ? 1 : 0)
			<< ",\"seen\":" << seen << ",\"spotted\":" << spottedBy(save, self);
		if (attrib())
		{
			line << ",\"en\":" << self->getEnergy();
		}
		if (exec.side >= 0 && exec.side < 3)
		{
			After &a = afterOf[exec.side][exec.unit];
			if (a.n++ == 0)
				a.first = exec.rec;
			a.last = exec.rec;
			a.turn = exec.turn;
			a.hp = self->getHealth();
			a.stun = self->getStunlevel();
		}
	}
	line << ",\"dmg\":" << dmg << ",\"stunned\":" << stunned << ",\"downed\":" << downed << ",\"fdmg\":" << fdmg << ",\"fdowned\":" << fdowned
		<< ",\"born\":" << born << ",\"trail\":[" << trail.str() << "]";
	if (attrib())
	{
		line << ",\"hits\":[" << hits.str() << "]";
	}
	line << "}";
	Log(LOG_INFO) << line.str();
	if (exec.expo.on)
	{
		if (self && !self->isOut() && self->getTile())
			expoWrite(save, self);
		else
			Log(LOG_INFO) << "[AIEXPO] {\"v\":1,\"rec\":" << exec.rec << ",\"unit\":" << exec.unit << ",\"turn\":" << exec.turn << ",\"cls\":\""
				<< expoClass(exec.expo.cls) << "\",\"out\":1}";
	}
	exec = Exec();
}

/// The side begins its next turn (or the battle is over): what the enemy's turn did to each unit that decided in the side's
/// last turn ([AIAFTER], joined to the records first..last).
void flushAfter(SavedBattleGame *save, int side, bool end)
{
	for (const auto &e : afterOf[side])
	{
		const BattleUnit *u = unitById(save, e.first);
		const After &a = e.second;
		std::ostringstream line;
		line << "[AIAFTER] {\"v\":1,\"side\":" << side << ",\"turn\":" << a.turn << ",\"now\":" << save->getTurn() << ",\"unit\":" << e.first
			<< ",\"first\":" << a.first << ",\"last\":" << a.last << ",\"n\":" << a.n << ",\"end\":" << (end ? 1 : 0);
		if (u)
		{
			const bool dead = u->getStatus() == STATUS_DEAD || u->getHealth() <= 0;
			line << ",\"dead\":" << (dead ? 1 : 0) << ",\"down\":" << (isDown(u) ? 1 : 0)
				<< ",\"hp\":" << u->getHealth() << ",\"hp_lost\":" << std::max(0, a.hp - u->getHealth())
				<< ",\"stun\":" << u->getStunlevel() << ",\"stun_gain\":" << std::max(0, u->getStunlevel() - a.stun)
				<< ",\"wounds\":" << u->getFatalWounds() << ",\"pos\":" << jpos(u->getPosition()) << ",\"spotted\":" << (dead ? 0 : spottedBy(save, u));
		}
		line << "}";
		Log(LOG_INFO) << line.str();
	}
	afterOf[side].clear();
}

/// OXCE_AI_ATTRIB_PROBE: how each unit was at the last stage of a turn change - taken when a side's turn ends (sideEnds),
/// compared at each stage of SavedBattleGame::endTurn, at each frame of the new side before its first decision ("frame")
/// and at that decision, or at the side's end when it made none ("start").
struct FxSnap { int hp, stun, energy, mana, status; };
std::map<int, FxSnap> fxPrev;
bool fxArmed = false;
int fxSide = -1, fxTurn = -1;

void fxTake(SavedBattleGame *save)
{
	fxPrev.clear();
	for (const auto *bu : *save->getUnits())
	{
		fxPrev[bu->getId()] = { bu->getHealth(), bu->getStunlevel(), bu->getEnergy(), bu->getMana(), (int)bu->getStatus() };
	}
}

/// One [AITURNFX] line per unit whose health, stun or status changed since the previous stage.
void fxStage(SavedBattleGame *save, const char *stage)
{
	if (!attrib() || !fxArmed)
	{
		return;
	}
	for (const auto *bu : *save->getUnits())
	{
		const auto p = fxPrev.find(bu->getId());
		if (p == fxPrev.end())
		{
			continue;
		}
		const FxSnap &a = p->second;
		if (a.hp == bu->getHealth() && a.stun == bu->getStunlevel() && a.status == (int)bu->getStatus())
		{
			continue;
		}
		const Tile *tile = bu->getTile();
		Log(LOG_INFO) << "[AITURNFX] {\"v\":1,\"stage\":\"" << stage << "\",\"turn\":" << save->getTurn() << ",\"side\":" << (int)save->getSide()
			<< ",\"unit\":" << bu->getId() << ",\"faction\":" << (int)bu->getFaction()
			<< ",\"hp\":[" << a.hp << "," << bu->getHealth() << "],\"stun\":[" << a.stun << "," << bu->getStunlevel()
			<< "],\"en\":[" << a.energy << "," << bu->getEnergy() << "],\"mana\":[" << a.mana << "," << bu->getMana() << "],\"status\":[" << a.status << "," << (int)bu->getStatus()
			<< "],\"wounds\":" << bu->getFatalWounds() << ",\"burn\":" << bu->getFire()
			<< ",\"smoke\":" << (tile ? tile->getSmoke() : -1) << ",\"fire\":" << (tile ? tile->getFire() : -1) << "}";
	}
	fxTake(save);
	if (std::string(stage) == "start")
	{
		fxArmed = false;
	}
}

/// The first decision of the new side, or the end of its turn when none of its units decided: what came after the turn
/// change's last stage - terrain explosions, units falling unconscious or dying when the state machine plays it out.
void fxStart(SavedBattleGame *save)
{
	if (fxArmed && fxSide != (int)save->getSide())
	{
		fxStage(save, "start");
	}
}

void recordTurn(SavedBattleGame *save)
{
	const int side = save->getSide();
	if (attrib() && fxArmed && fxSide != side)
	{
		fxStage(save, "frame"); // the new side's first frame, before its turn record; "start" comes at its first decision
	}
	if (!record() || (side == seenSide && save->getTurn() == seenTurn))
	{
		return;
	}
	seenSide = side;
	seenTurn = save->getTurn();
	if (side >= 0 && side < 3)
	{
		flushExec(save); // the other side's last action, if its turn end was not seen
		flushAfter(save, side, false);
	}
}

void recordEnd(SavedBattleGame *save)
{
	if (!record())
	{
		return;
	}
	flushExec(save);
	for (int side = 0; side < 3; ++side)
	{
		flushAfter(save, side, true);
	}
}

}

namespace
{

/// The pathfinding profile (pathProf): the asks of the decision being made, keyed by what they ask. An ask asked again
/// within the decision is a repeat; asked in the next decision with the battle unchanged (pathRevision) - a cross repeat.
struct PathAskStat { int n = 0; uint64_t answer = 0; int algo = 0, len = 0, cost = 0; long long ns = 0; const void *site = nullptr; };
struct PathSiteStat { int kind = 0; long long n = 0, rep = 0, ns = 0, repNs = 0; };
struct PathCounts
{
	long long calls = 0, rep = 0, ns = 0, repNs = 0, cross = 0, crossNs = 0, mismatch = 0, crossMismatch = 0;
	long long calc = 0, reach = 0, bres = 0, astar = 0, nopath = 0;
	void add(const PathCounts &o)
	{
		calls += o.calls; rep += o.rep; ns += o.ns; repNs += o.repNs; cross += o.cross; crossNs += o.crossNs;
		mismatch += o.mismatch; crossMismatch += o.crossMismatch;
		calc += o.calc; reach += o.reach; bres += o.bres; astar += o.astar; nopath += o.nopath;
	}
};
struct PathDecision : PathCounts
{
	bool open = false;
	int unit = 0;
	bool sameRev = false;
	uint64_t rev = 0;
	std::chrono::steady_clock::time_point t0;
	std::unordered_map<uint64_t, PathAskStat> asks;
};
PathDecision pathNow, pathLast;
/// the battle's totals; pathOutside - asks made between decisions (the walk itself, the game's own checks)
PathCounts pathAll, pathOutside;
long long pathDecisions = 0, pathSameRev = 0, pathThinkNs = 0, pathUniq = 0, pathMisLogged = 0;
std::map<const void *, PathSiteStat> pathSites;

/// A repeat that came back different: the first 40 per battle in full, to see what the same ask can answer differently
void pathMismatch(const char *how, int kind, const BattleUnit *unit, const Position &from, const Position &to, int bam, int maxTU,
	int tu, int energy, const PathAskStat &was, int algo, int len, int cost, long long ns, const void *site)
{
	if (pathMisLogged++ >= 40)
	{
		return;
	}
	Log(LOG_INFO) << "[AIPF] " << how << " kind=" << (kind == 1 ? "calc" : "reach") << " unit=" << unit->getId() << " from=" << from << " to=" << to
		<< " bam=" << bam << " max=" << maxTU << " tu=" << tu << " en=" << energy
		<< " was=" << was.algo << "/" << was.len << "/" << was.cost << " now=" << algo << "/" << len << "/" << cost
		<< " us=" << was.ns / 1000 << "/" << ns / 1000 << " nth=" << was.n + 1
		<< " site0=0x" << std::hex << reinterpret_cast<std::uintptr_t>(was.site) << " site=0x" << reinterpret_cast<std::uintptr_t>(site) << std::dec;
}

/// What the pathfinder's answers depend on besides the ask: where every unit stands (a unit blocks a tile) and whether it is
/// out, the map's parts, doors, fire and smoke. Not the TU: the asking unit's budget is in the key, the others' do not matter.
uint64_t pathRevision(SavedBattleGame *save)
{
	StateHash h;
	for (const auto *bu : *save->getUnits())
	{
		h.add(bu->getId());
		h.add(bu->getPosition().x); h.add(bu->getPosition().y); h.add(bu->getPosition().z);
		h.add((int)bu->getStatus()); h.add(bu->isOut() ? 1 : 0);
	}
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *tile = save->getTile(i);
		for (int part = O_FLOOR; part < O_MAX; ++part)
		{
			int id = -1, set = -1;
			tile->getMapData(&id, &set, (TilePart)part);
			h.add(id * 256 + set);
			h.add(tile->isUfoDoorOpen((TilePart)part) ? 1 : 0);
		}
		h.add(tile->getFire()); h.add(tile->getSmoke());
	}
	return h.h;
}

void pathOpen(SavedBattleGame *save, const BattleUnit *unit)
{
	if (!pathProf())
	{
		return;
	}
	pathLast = std::move(pathNow);
	pathNow = PathDecision();
	pathNow.open = true;
	pathNow.unit = unit->getId();
	pathNow.rev = pathRevision(save);
	pathNow.sameRev = pathLast.unit != 0 && pathLast.rev == pathNow.rev;
	pathNow.t0 = std::chrono::steady_clock::now();
}

/// One line per decision: what it asked, how much of it again, what it cost (microseconds), against the time of the whole think.
void pathClose(const BattleUnit *unit)
{
	if (!pathProf() || !pathNow.open)
	{
		return;
	}
	const long long thinkNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - pathNow.t0).count();
	Log(LOG_INFO) << "[AIPF] unit=" << unit->getId() << " same=" << (pathNow.sameRev ? 1 : 0) << " tt=" << thinkNs / 1000
		<< " n=" << pathNow.calls << " u=" << pathNow.asks.size() << " r=" << pathNow.rep << " t=" << pathNow.ns / 1000 << " tr=" << pathNow.repNs / 1000
		<< " x=" << pathNow.cross << " tx=" << pathNow.crossNs / 1000 << " mis=" << pathNow.mismatch << " xmis=" << pathNow.crossMismatch
		<< " calc=" << pathNow.calc << " reach=" << pathNow.reach << " bres=" << pathNow.bres << " astar=" << pathNow.astar << " nopath=" << pathNow.nopath;
	pathAll.add(pathNow);
	++pathDecisions;
	pathSameRev += pathNow.sameRev ? 1 : 0;
	pathThinkNs += thinkNs;
	pathUniq += (long long)pathNow.asks.size();
	pathNow.open = false;
}

void pathReport()
{
	if (!pathProf())
	{
		return;
	}
	// the anchor is a function of this build: path_prof.py takes its address in the exe (nm) to turn every site into a name
	Log(LOG_INFO) << "[AIPF] total decisions=" << pathDecisions << " same=" << pathSameRev << " tt=" << pathThinkNs / 1000
		<< " n=" << pathAll.calls << " u=" << pathUniq << " r=" << pathAll.rep << " t=" << pathAll.ns / 1000 << " tr=" << pathAll.repNs / 1000
		<< " x=" << pathAll.cross << " tx=" << pathAll.crossNs / 1000 << " mis=" << pathAll.mismatch << " xmis=" << pathAll.crossMismatch
		<< " calc=" << pathAll.calc << " reach=" << pathAll.reach << " bres=" << pathAll.bres << " astar=" << pathAll.astar << " nopath=" << pathAll.nopath
		<< " outside_n=" << pathOutside.calls << " outside_t=" << pathOutside.ns / 1000
		<< " outside_calc=" << pathOutside.calc << " outside_reach=" << pathOutside.reach
		<< " anchor=0x" << std::hex << reinterpret_cast<std::uintptr_t>(&active) << std::dec;
	std::vector<std::pair<const void *, PathSiteStat>> sites(pathSites.begin(), pathSites.end());
	std::sort(sites.begin(), sites.end(), [](const auto &a, const auto &b) { return a.second.ns > b.second.ns; });
	for (const auto &s : sites)
	{
		Log(LOG_INFO) << "[AIPF] site=0x" << std::hex << reinterpret_cast<std::uintptr_t>(s.first) << std::dec
			<< " kind=" << (s.second.kind == 1 ? "calc" : "reach") << " n=" << s.second.n << " r=" << s.second.rep
			<< " t=" << s.second.ns / 1000 << " tr=" << s.second.repNs / 1000;
	}
}

}

bool pathProf()
{
	static const bool on = active() && envOn("OXCE_AI_PATHPROF");
	return on;
}

void pathAsk(int kind, int algo, const BattleUnit *unit, const Position &from, const Position &to, int bam,
	const BattleUnit *missileTarget, int maxTU, int tu, int energy, unsigned long long answer, int len, int cost, long long ns, const void *site)
{
	if (!pathProf())
	{
		return;
	}
	PathSiteStat &s = pathSites[site];
	s.kind = kind;
	++s.n;
	s.ns += ns;
	if (!pathNow.open)
	{
		++pathOutside.calls;
		pathOutside.ns += ns;
		++(kind == 1 ? pathOutside.calc : pathOutside.reach);
		return;
	}
	StateHash k;
	k.add(kind); k.add(unit->getId());
	k.add(from.x); k.add(from.y); k.add(from.z); k.add(to.x); k.add(to.y); k.add(to.z);
	k.add(bam); k.add(missileTarget ? missileTarget->getId() : -1); k.add(maxTU); k.add(tu); k.add(energy);
	PathAskStat &a = pathNow.asks[k.h];
	if (a.n > 0)
	{
		++pathNow.rep;
		pathNow.repNs += ns;
		++s.rep;
		s.repNs += ns;
		if (a.answer != answer)
		{
			++pathNow.mismatch;
			pathMismatch("mis", kind, unit, from, to, bam, maxTU, tu, energy, a, algo, len, cost, ns, site);
		}
	}
	else
	{
		a.answer = answer;
		a.algo = algo; a.len = len; a.cost = cost; a.ns = ns; a.site = site;
		if (pathNow.sameRev)
		{
			auto p = pathLast.asks.find(k.h);
			if (p != pathLast.asks.end())
			{
				++pathNow.cross;
				pathNow.crossNs += ns;
				if (p->second.answer != answer)
				{
					++pathNow.crossMismatch;
					pathMismatch("xmis", kind, unit, from, to, bam, maxTU, tu, energy, p->second, algo, len, cost, ns, site);
				}
			}
		}
	}
	++a.n;
	++pathNow.calls;
	pathNow.ns += ns;
	++(kind == 1 ? pathNow.calc : pathNow.reach);
	if (algo == 1) ++pathNow.bres;
	else if (algo == 2) ++pathNow.astar;
	else if (algo == 3) ++pathNow.nopath;
}

namespace
{
// the battle of the think that comes next: BattleUnit::think runs the medikit check (medikitBefore / medikitAfter) right after
const SavedBattleGame *thinkSave = nullptr;
}

bool postWalkFix()
{
	static const bool on = bot(); // clean1: P0-B always in the bench
	return on;
}

bool counterFix()
{
	static const bool on = active(); // clean1: P0-C always in the bench
	return on;
}

bool counterCheck(SavedBattleGame *save, const BattleUnit *unit, int counter)
{
	if ((!counterFix() && !r2Foe(unit)) || counter == 0)
	{
		return false;
	}
	// the counter is another unit's (or another turn's): reset
	return unit->getId() != counterUnit || save->getTurn() != counterTurn || (int)save->getSide() != counterSide;
}

void counterOwn(SavedBattleGame *save, const BattleUnit *unit, int)
{
	if (!active())
	{
		return;
	}
	counterUnit = unit->getId();
	counterTurn = save->getTurn();
	counterSide = (int)save->getSide();
}

bool secondPassWrapped(SavedBattleGame *save, const BattleUnit *left, const BattleUnit *selected)
{
	if (!botTurn(save)) // clean2: P0-D always in the bench, on the bot's turn
	{
		return r2Foe(left) ? wrappedByPlace(save, left, selected) : selected->getId() <= left->getId();
	}
	// selectPlayerUnit goes forward from the left unit and wraps to the vector's start: the new unit is not further on
	// along this turn's traversal, which began at passStartIdx (the player's turn begins with the unit last selected)
	const auto *units = save->getUnits();
	const int n = (int)units->size();
	auto along = [units, n](const BattleUnit *u)
	{
		auto i = std::find(units->begin(), units->end(), u);
		const int k = i == units->end() ? -1 : (int)(i - units->begin());
		return ((k - passStartIdx) % n + n) % n;
	};
	return along(selected) <= along(left);
}

void passStartNote(SavedBattleGame *save, const BattleUnit *unit)
{
	if (!active())
	{
		return;
	}
	if (save != passStartSave || save->getTurn() != passStartTurn || (int)save->getSide() != passStartSide)
	{
		const auto *units = save->getUnits();
		auto i = std::find(units->begin(), units->end(), unit);
		passStartSave = save;
		passStartTurn = save->getTurn();
		passStartSide = (int)save->getSide();
		passStartIdx = i == units->end() ? 0 : (int)(i - units->begin());
	}
}

bool astarCostFix()
{
	static const bool on = active(); // clean1: U1 always in the bench
	return on;
}

bool escapeSignFix()
{
	static const bool on = active(); // clean1: U2 always in the bench
	return on;
}

bool staleEscapeFix()
{
	static const bool on = active(); // clean1: U3-A and U3-B always in the bench
	return on;
}

bool oxceFixes()
{
	// the play mode has every clean fix on (active()), these with them; the harness only by its switch, so the runs measured
	// before them keep their decisions
	static const bool on = play() || (harness() && envOn("OXCE_AI_OXCE_FIXES"));
	return on;
}

bool upstreamSpot()
{
	static const bool on = active(); // clean1: upstream 6ee48e7d1 always in the bench
	return on;
}

bool upstreamVis()
{
	static const bool on = active(); // clean1: upstream 613ec4a28 always in the bench
	return on;
}

bool upstreamSees(const BattleUnit *viewer, const BattleUnit *target, int)
{
	if (upstreamVis())
	{
		return viewer->hasVisibleUnit(target);
	}
	const auto *vis = const_cast<BattleUnit *>(viewer)->getVisibleUnits();
	return std::find(vis->begin(), vis->end(), target) != vis->end();
}

bool postWalkAi(const SavedBattleGame *save, const BattleUnit *unit, bool panicHandled)
{
	return postWalkFix() && botTurn(save) && unit->getFaction() == FACTION_PLAYER && panicHandled;
}

void postWalkBegin(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action, bool aiBranch)
{
	if (!active())
	{
		return;
	}
	// what the AI branch of postPathProcedures would do with this walk's decision, in its order: a charge, else hiding,
	// else the final facing
	PostWalk &w = postWalkNow;
	w = PostWalk();
	postWalkMeleeUnit = -1;
	w.unit = unit->getId();
	w.ai = aiBranch;
	w.finalFacing = action.finalFacing;
	w.finalAction = action.finalAction;
	w.dir0 = unit->getDirection();
	w.resel0 = unit->reselectAllowed();
	if (BattleUnit *charging = unit->getCharging())
	{
		w.charge = true;
		w.want = save->getTileEngine()->getDirectionTo(unit->getPosition(), charging->getPosition());
		w.inRange = save->getTileEngine()->validMeleeRange(unit, charging, w.want);
	}
	else if (unit->isHiding())
	{
		w.hide = true;
		w.want = (unit->getDirection() + 4) % 8;
	}
	else
	{
		w.want = action.finalFacing >= 8 ? action.finalFacing - 8 : action.finalFacing;
	}
}

void postWalkEnd(SavedBattleGame *save, const BattleUnit *unit, bool meleePushed)
{
	if (!active() || postWalkNow.unit != unit->getId())
	{
		return;
	}
	const PostWalk &w = postWalkNow;
	int *c = postWalkCount[unit->getFaction() != FACTION_PLAYER];
	const int dir1 = unit->getDirection();
	const bool noresel = !unit->reselectAllowed();
	const bool turnReq = w.want != -1 && w.want != w.dir0;
	++c[PW_WALKS];
	if (w.finalAction)
	{
		++c[PW_FA_REQ];
		c[PW_FA_EXEC] += noresel;
	}
	if (turnReq)
	{
		++c[PW_TURN_REQ];
		c[PW_TURN_EXEC] += dir1 == w.want;
	}
	if (w.charge && w.inRange)
	{
		++c[PW_MELEE_REQ];
		c[PW_MELEE_PUSH] += meleePushed;
	}
	if (w.hide)
	{
		++c[PW_HIDE_REQ];
		c[PW_HIDE_EXEC] += !unit->isHiding() && dir1 == w.want;
	}
	if (meleePushed)
	{
		postWalkMeleeUnit = unit->getId();
	}
	if (w.finalAction || turnReq || w.charge || w.hide)
	{
		Log(LOG_INFO) << "[AIPOSTWALK] rec=" << recordNo - 1 << " turn=" << save->getTurn() << " side=" << (int)save->getSide()
			<< " unit=" << w.unit << " ai=" << w.ai << " fa=" << w.finalAction << " ff=" << w.finalFacing
			<< " charge=" << w.charge << " range=" << w.inRange << " hide=" << w.hide << " want=" << w.want
			<< " dir0=" << w.dir0 << " dir1=" << dir1 << " resel0=" << w.resel0 << " noresel=" << noresel
			<< " melee=" << meleePushed;
	}
}

void postWalkMelee(const BattleUnit *unit)
{
	if (!active() || postWalkMeleeUnit != unit->getId())
	{
		return;
	}
	postWalkMeleeUnit = -1;
	++postWalkCount[unit->getFaction() != FACTION_PLAYER][PW_MELEE_BEGUN];
}

void beforeThink(SavedBattleGame *save, BattleUnit *unit)
{
	thinkSave = save;
	if (!active())
	{
		return;
	}
	postWalkMeleeUnit = -1;
	if (knownOccupantPath())
	{
		// KNOWN_OCCUPANT_PATH_V1: the decision's count of blocked tiles starts with its first think
		save->getPathfinding()->takeKnownOccupantHits();
	}
	rngBefore = RNG::getSeed();
	aiBefore = unit->getAIModule() ? unit->getAIModule()->probeHash() : 0;
	pathOpen(save, unit);
	if (record())
	{
		flushExec(save);
		if (attrib())
		{
			fxStart(save);
		}
		pending = Pending();
		pending.unit = unit->getId();
		pending.pos = unit->getPosition();
		pending.dir = unit->getDirection();
		pending.tu = unit->getTimeUnits();
		pending.hp = unit->getHealth();
		pending.stun = unit->getStunlevel();
		pending.morale = unit->getMorale();
		pending.kneel = unit->isKneeled();
		pending.trace = traced(recordNo);
		for (const auto *bu : *save->getUnits())
		{
			pending.units[bu->getId()] = { bu->getHealth(), bu->getStunlevel(), isDown(bu), (int)bu->getFaction() };
		}
		pending.energy = unit->getEnergy();
		const auto mem = stopMem.find(unit->getId());
		if (mem != stopMem.end() && mem->second.turn == save->getTurn() && mem->second.from == unit->getPosition())
		{
			pending.krWatch = true;
			pending.krDec = knownRevision(save, unit);
		}
		const int spends = reachReuse() ? spendsBeforeThink(save, unit) : 0;
		if (reachReuse() && !spends)
		{
			// the moves come from the think's own findReachable (reachTaken), the same ask this would make
			pending.set = AiCandidates::generate(save, unit, false);
			pending.wantReach = true;
		}
		else
		{
			pending.set = AiCandidates::generate(save, unit);
			if (spends)
			{
				++reachOwnN;
				++(spends == 1 ? reachOwnAbortN : spends == 2 ? reachOwnReloadN : reachOwnMedikitN);
			}
		}
		// the list must not change the battle: it may not draw a random number
		pending.rngTouched = RNG::getSeed() != rngBefore;
	}
}

bool reachWanted(const BattleUnit *unit, const BattleActionCost &cost)
{
	if (!record() || !pending.wantReach || pending.unit != unit->getId() || cost.Time != 0 || cost.Energy != 0)
	{
		return false;
	}
	if (unit->getTimeUnits() != pending.tu || unit->getEnergy() != pending.energy)
	{
		// the think spent before it asked (the AI freeze workaround clears the time units): not the record's ask
		++reachTuDiffN;
		return false;
	}
	return true;
}

void reachTaken(SavedBattleGame *save, std::vector<std::pair<int, int>> &&reach)
{
	AiCandidates::addMoves(save, pending.set, reach);
	pending.wantReach = false;
	++reachTakenN;
}

namespace
{

/// One setupAmbush call under the ambush profile.
struct AmbushCall
{
	bool open = false;
	int unit = -1, enemy = -1, enemyTu = 0;
	Position unitPos, enemyPos;
	std::chrono::steady_clock::time_point t0, mark;
	/// nodes per stage: looked at, near and in reach, hidden, own path ok
	int stage[4] = {};
	/// own searches: count, got there, expanded nodes, time
	int ownN = 0, ownOk = 0, ownExp = 0;
	long long ownNs = 0;
	/// enemy searches: got there or not, their expanded nodes and time apart, best changes
	int eok = 0, efail = 0, expOk = 0, expFail = 0, taken = 0;
	long long nsOk = 0, nsFail = 0;
	/// the negative memo: searches skipped, searches run to verify it and how many of those disagreed
	int memoSkip = 0, memoVerify = 0, memoBad = 0;
	/// the enemy search waiting for its score line
	bool nodeOpen = false;
	std::ostringstream node;
};
AmbushCall amb;
/// totals over the battle: calls, calls that chose a node, calls that stopped early, and the sums of the fields above
int ambCalls = 0, ambChosen = 0, ambFast = 0;
long long ambStage[4] = {}, ambOwnN = 0, ambOwnOk = 0, ambOwnExp = 0, ambOwnNs = 0;
long long ambEok = 0, ambEfail = 0, ambExpOk = 0, ambExpFail = 0, ambNsOk = 0, ambNsFail = 0, ambTaken = 0, ambNs = 0;
/// the negative memo over the battle, counted with or without the profile (the gate reads this line)
long long memoSkipN = 0, memoVerifyN = 0, memoBadN = 0;

void ambushReport()
{
	if (ambushMemo())
	{
		Log(LOG_INFO) << "[AIAMBMEMO] mode=" << ambushMemo() << " skip=" << memoSkipN << " verify=" << memoVerifyN << " bad=" << memoBadN;
	}
	if (!ambushProf())
	{
		return;
	}
	Log(LOG_INFO) << "[AIAMB] total calls=" << ambCalls << " chosen=" << ambChosen << " fast=" << ambFast
		<< " nodes=" << ambStage[0] << " near=" << ambStage[1] << " hidden=" << ambStage[2] << " own=" << ambStage[3]
		<< " ownn=" << ambOwnN << " ownok=" << ambOwnOk << " ownexp=" << ambOwnExp << " ownus=" << ambOwnNs / 1000
		<< " eok=" << ambEok << " efail=" << ambEfail << " expok=" << ambExpOk << " expfail=" << ambExpFail
		<< " tok=" << ambNsOk / 1000 << " tfail=" << ambNsFail / 1000 << " taken=" << ambTaken
		<< " memo=" << memoSkipN << " mver=" << memoVerifyN << " mbad=" << memoBadN << " us=" << ambNs / 1000;
}

/// The escape audit (OXCE_AI_ESCAPEPROF): per faction, setupEscape calls and its candidate tiles - with no tile, reachable,
/// unreachable - with the canTargetUnit traces getSpottingUnits ran for each kind and the time they took.
struct EscapeCount { long long calls = 0, notile = 0, reach = 0, unreach = 0, traceReach = 0, traceUnreach = 0, nsReach = 0, nsUnreach = 0; };
EscapeCount esc[3];
/// canTargetUnit traces of getSpottingUnits so far (any caller), and where the candidate's count and clock started
long long escTraces = 0, escTraceMark = 0;
std::chrono::steady_clock::time_point escMark;
/// candidates dropped before their traces by ESCAPE_REACH_FIRST_V1 (counted without the profile)
long long escSkipN = 0;

void escapeReport()
{
	if (active())
	{
		// the flag's own line, written without the profile: the proof of which artefact played (R-087, R-105)
		Log(LOG_INFO) << "[AIESCRF] mode=" << (escapeReachFirst() ? 1 : 0) << " skipped=" << escSkipN;
	}
	if (!escapeProf())
	{
		return;
	}
	static const char *const sides[3] = { "player", "hostile", "neutral" };
	auto put = [](const char *side, const EscapeCount &e)
	{
		Log(LOG_INFO) << "[AIESC] side=" << side << " escape_calls=" << e.calls
			<< " escape_candidates_total=" << e.notile + e.reach + e.unreach << " escape_candidates_reachable=" << e.reach
			<< " escape_candidates_unreachable=" << e.unreach << " escape_candidates_notile=" << e.notile
			<< " canTargetUnit_calls_on_reachable=" << e.traceReach << " canTargetUnit_calls_on_unreachable=" << e.traceUnreach
			<< " time_on_reachable_us=" << e.nsReach / 1000 << " time_wasted_on_unreachable_us=" << e.nsUnreach / 1000;
	};
	EscapeCount all;
	for (int f = 0; f < 3; ++f)
	{
		const EscapeCount &e = esc[f];
		if (!e.calls) continue;
		put(sides[f], e);
		all.calls += e.calls; all.notile += e.notile; all.reach += e.reach; all.unreach += e.unreach;
		all.traceReach += e.traceReach; all.traceUnreach += e.traceUnreach; all.nsReach += e.nsReach; all.nsUnreach += e.nsUnreach;
	}
	put("all", all);
}

}

bool ambushProf()
{
	static const bool on = active() && envOn("OXCE_AI_AMBUSHPROF");
	return on;
}

int ambushMemo()
{
	static const int mode = active() ? (int)param("OXCE_AI_AMBUSH_MEMO", 0) : 0;
	return mode;
}

void ambushMemoNode(const Position &pos, bool skipped, bool ok, int own, int score, int best)
{
	if (skipped) { ++memoSkipN; } else { ++memoVerifyN; memoBadN += ok ? 1 : 0; }
	if (!amb.open)
	{
		return;
	}
	if (!skipped)
	{
		++amb.memoVerify;
		amb.memoBad += ok ? 1 : 0;
		return; // the search ran: ambushEnemy writes its line as usual
	}
	++amb.memoSkip;
	Log(LOG_INFO) << "[AIAMBN] u=" << amb.unit << " e=" << amb.enemy << " pos=" << pos.x << "," << pos.y << "," << pos.z
		<< " d=" << Position::distance2d(pos, amb.unitPos) << " de=" << Position::distance2d(pos, amb.enemyPos) << " dze=" << pos.z - amb.enemyPos.z
		<< " own=" << own << " ok=0 cost=0 len=0 exp=0 us=0 s0=" << score << " best=" << best << " cover=-1 s=" << score << " take=0 memo=1";
}

int bestCell()
{
	static const int bits = active() ? (int)param("OXCE_AI_BEST_CELL", 0) & 63 : 0;
	return bits;
}

bool cellProf()
{
	static const bool on = active() && envOn("OXCE_AI_CELLPROF");
	return on;
}

Pathfinding *cellPathfinding(SavedBattleGame *save)
{
	if (!cellProf())
	{
		return nullptr;
	}
	// one per battle: its nodes are the map's tiles (a new battle may get the old one's address - the size is checked too)
	static std::unique_ptr<Pathfinding> pf;
	static const SavedBattleGame *of = nullptr;
	static int ofX = 0, ofY = 0, ofZ = 0;
	if (!pf || of != save || ofX != save->getMapSizeX() || ofY != save->getMapSizeY() || ofZ != save->getMapSizeZ())
	{
		pf.reset(new Pathfinding(save));
		of = save;
		ofX = save->getMapSizeX();
		ofY = save->getMapSizeY();
		ofZ = save->getMapSizeZ();
	}
	return pf.get();
}

void cellSearch(SavedBattleGame *save, const BattleUnit *unit, const char *ctx, const CellStat &s)
{
	if (!cellProf())
	{
		return;
	}
	auto sc = [](int v) { return v == INT_MIN ? std::string("null") : std::to_string(v); };
	Log(LOG_INFO) << "[AICELL] {\"ctx\":\"" << ctx << "\",\"turn\":" << save->getTurn() << ",\"unit\":" << unit->getId()
		<< ",\"side\":" << (int)unit->getFaction() << ",\"type\":\"" << unit->getType() << "\",\"tu\":" << unit->getTimeUnits()
		<< ",\"z\":" << unit->getPosition().z << ",\"mapZ\":" << save->getMapSizeZ() << ",\"thr\":" << s.threshold
		<< ",\"ns\":" << s.ns << ",\"window\":" << s.window << ",\"scanned\":" << s.scanned << ",\"passed\":" << s.passed
		<< ",\"breakAt\":" << s.breakAt << ",\"chosen\":" << sc(s.chosen)
		<< ",\"nsFull\":" << s.nsFull << ",\"full\":" << s.full << ",\"fullAbove\":" << s.fullAbove << ",\"best\":" << sc(s.best)
		<< ",\"rank\":" << s.rank << ",\"mismatch\":" << s.mismatch
		<< ",\"nsZ\":" << s.nsZ << ",\"zCand\":" << s.zCand << ",\"zScored\":" << s.zScored << ",\"zBest\":" << sc(s.zBest)
		<< ",\"nsFar\":" << s.nsFar << ",\"farCand\":" << s.farCand << ",\"farScored\":" << s.farScored << ",\"farBest\":" << sc(s.farBest)
		<< ",\"dist\":" << s.dist << ",\"dz\":" << s.dz << ",\"seen\":" << s.seen << ",\"blk\":" << s.blk
		<< ",\"blkArmor\":" << s.blkArmor << ",\"blkDist\":" << s.blkDist
		<< ",\"power\":" << s.power << ",\"method\":" << s.method << ",\"toTile\":" << s.toTile << ",\"rad\":" << s.rad
		<< ",\"maxTile\":" << s.maxTile << ",\"gren\":" << s.gren << "}";
}

void ambushBegin(SavedBattleGame *save, const BattleUnit *unit, const BattleUnit *enemy)
{
	if (!ambushProf())
	{
		return;
	}
	(void)save;
	amb = AmbushCall();
	amb.open = true;
	amb.unit = unit->getId();
	amb.enemy = enemy->getId();
	amb.enemyTu = enemy->getTimeUnits();
	amb.unitPos = unit->getPosition();
	amb.enemyPos = enemy->getPosition();
	amb.t0 = std::chrono::steady_clock::now();
}

void ambushNode(int stage)
{
	if (stage == 2)
	{
		hypoAmbushAccepted();
	}
	if (amb.open && stage >= 0 && stage < 4)
	{
		++amb.stage[stage];
	}
}

void ambushMark()
{
	if (amb.open)
	{
		amb.mark = std::chrono::steady_clock::now();
	}
}

void ambushOwn(bool ok, int tu, int expanded)
{
	if (!amb.open)
	{
		return;
	}
	(void)tu;
	++amb.ownN;
	amb.ownOk += ok ? 1 : 0;
	amb.ownExp += expanded;
	amb.ownNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - amb.mark).count();
}

void ambushEnemy(const Position &pos, bool ok, int cost, int len, int expanded, int own, int score, int best)
{
	if (!amb.open)
	{
		return;
	}
	const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - amb.mark).count();
	if (ok) { ++amb.eok; amb.expOk += expanded; amb.nsOk += ns; }
	else { ++amb.efail; amb.expFail += expanded; amb.nsFail += ns; }
	// one line per enemy search: where, how far from both, what the unit's own path cost, what the enemy's search gave and cost,
	// the score before cover against the best so far; the cover and the outcome follow from ambushScored when the enemy got there
	amb.node.str("");
	amb.node << "[AIAMBN] u=" << amb.unit << " e=" << amb.enemy << " pos=" << pos.x << "," << pos.y << "," << pos.z
		<< " d=" << Position::distance2d(pos, amb.unitPos) << " de=" << Position::distance2d(pos, amb.enemyPos) << " dze=" << pos.z - amb.enemyPos.z
		<< " own=" << own << " ok=" << (ok ? 1 : 0) << " cost=" << cost << " len=" << len << " exp=" << expanded << " us=" << ns / 1000
		<< " s0=" << score << " best=" << best;
	if (ok)
	{
		amb.nodeOpen = true;
	}
	else
	{
		Log(LOG_INFO) << amb.node.str() << " cover=-1 s=" << score << " take=0";
	}
}

void ambushScored(int score, bool cover, bool taken)
{
	if (!amb.open || !amb.nodeOpen)
	{
		return;
	}
	amb.nodeOpen = false;
	amb.taken += taken ? 1 : 0;
	Log(LOG_INFO) << amb.node.str() << " cover=" << (cover ? 1 : 0) << " s=" << score << " take=" << (taken ? 1 : 0);
}

void ambushEnd(bool chosen, int best, const Position &target, int tus, bool fast)
{
	if (!amb.open)
	{
		return;
	}
	amb.open = false;
	const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - amb.t0).count();
	Log(LOG_INFO) << "[AIAMB] u=" << amb.unit << " e=" << amb.enemy << " etu=" << amb.enemyTu
		<< " upos=" << amb.unitPos.x << "," << amb.unitPos.y << "," << amb.unitPos.z << " epos=" << amb.enemyPos.x << "," << amb.enemyPos.y << "," << amb.enemyPos.z
		<< " nodes=" << amb.stage[0] << " near=" << amb.stage[1] << " hidden=" << amb.stage[2] << " own=" << amb.stage[3]
		<< " ownn=" << amb.ownN << " ownok=" << amb.ownOk << " ownexp=" << amb.ownExp << " ownus=" << amb.ownNs / 1000
		<< " eok=" << amb.eok << " efail=" << amb.efail << " expok=" << amb.expOk << " expfail=" << amb.expFail
		<< " tok=" << amb.nsOk / 1000 << " tfail=" << amb.nsFail / 1000 << " taken=" << amb.taken
		<< " memo=" << amb.memoSkip << " mver=" << amb.memoVerify << " mbad=" << amb.memoBad
		<< " chosen=" << (chosen ? 1 : 0) << " best=" << best << " target=" << target.x << "," << target.y << "," << target.z << " tus=" << tus
		<< " fast=" << (fast ? 1 : 0) << " us=" << ns / 1000;
	++ambCalls;
	ambChosen += chosen ? 1 : 0;
	ambFast += fast ? 1 : 0;
	for (int i = 0; i < 4; ++i) ambStage[i] += amb.stage[i];
	ambOwnN += amb.ownN; ambOwnOk += amb.ownOk; ambOwnExp += amb.ownExp; ambOwnNs += amb.ownNs;
	ambEok += amb.eok; ambEfail += amb.efail; ambExpOk += amb.expOk; ambExpFail += amb.expFail;
	ambNsOk += amb.nsOk; ambNsFail += amb.nsFail; ambTaken += amb.taken; ambNs += ns;
}

bool escapeProf()
{
	static const bool on = active() && envOn("OXCE_AI_ESCAPEPROF");
	return on;
}

void escapeBegin(const BattleUnit *unit)
{
	if (escapeProf()) ++esc[(int)unit->getFaction()].calls;
}

void escapeTarget()
{
	if (escapeProf()) ++escTraces;
}

void escapeMark()
{
	if (!escapeProf())
	{
		return;
	}
	escTraceMark = escTraces;
	escMark = std::chrono::steady_clock::now();
}

void escapeProbe(const BattleUnit *unit, int kind)
{
	if (!escapeProf())
	{
		return;
	}
	EscapeCount &e = esc[(int)unit->getFaction()];
	if (kind == 2)
	{
		++e.notile;
		return;
	}
	const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - escMark).count();
	const long long traces = escTraces - escTraceMark;
	if (kind == 1) { ++e.reach; e.traceReach += traces; e.nsReach += ns; }
	else { ++e.unreach; e.traceUnreach += traces; e.nsUnreach += ns; }
}

bool escapeReachFirst()
{
	static const bool on = active() && envOn("OXCE_AI_ESCAPE_REACH_FIRST");
	return on;
}

void escapeSkipped()
{
	++escSkipN;
}

namespace
{

/// The FOV-on-step audit (OXCE_AI_WALKFOVPROF, docs/research/ai-path-audit-2026-10-01.md, п. 14). UnitWalkBState::think calls
/// BattlescapeState::updateSoldierInfo after every finished step "to update the TU display"; on the player's side that call
/// recalculates the selected unit's whole field of view - its visible tiles and units - and the step's own event FOV around
/// the walker follows a few lines later. The audit reads only: a snapshot of the selected unit's sight before the call, one
/// after it, one more after the step's FOV - what the call changed, what of that the step's FOV kept, how long the call took.
struct WalkFovSnap
{
	std::vector<const BattleUnit *> units;   // the selected unit's visible units, sorted
	std::vector<const BattleUnit *> spotted; // its units spotted this turn, sorted
	std::vector<const Tile *> tiles;         // its visible tiles, sorted
	std::vector<char> seen;                  // BattleUnit::getVisible of every unit of the battle
	std::vector<int> since, snipers;         // turnsSinceSpotted / turnsLeftSpottedForSnipers by the selected unit's faction, every unit
	long long discovered = 0;                // discovered floors and walls of the whole map
};
struct WalkFovCount
{
	long long calls = 0, ran = 0, selWalker = 0, selOther = 0, walker[4] = {}; // walker: 0 player's side by a human, 1 by the bot, 2 the AI's side, 3 other
	long long nsRan = 0, nsNoop = 0, nsProbe = 0;
	long long tilesCalls = 0, tilesAdded = 0, tilesRemoved = 0, discCalls = 0, discTiles = 0;
	long long unitsCalls = 0, unitsAdded = 0, unitsRemoved = 0, spottedCalls = 0, spottedAdded = 0;
	long long seenHostile = 0, seenOther = 0, sinceReset = 0, snipersSet = 0;
	long long confirmed = 0, notConfirmed = 0, spottedNotConfirmed = 0, removedBack = 0, stepChanged = 0, noConfirm = 0;
};
WalkFovCount wfc;
WalkFovSnap wfS0, wfS1;
std::vector<const BattleUnit *> wfAdded, wfRemoved, wfSpotted; // what the call added to, removed from, spotted for the selected unit
const BattleUnit *wfSel = 0;
bool wfRan = false, wfPendingAfter = false, wfPendingConfirm = false;
std::chrono::steady_clock::time_point wfMark;

void walkFovTake(WalkFovSnap &s, SavedBattleGame *save, BattleUnit *sel, bool tiles = true)
{
	s.units.assign(sel->getVisibleUnits()->begin(), sel->getVisibleUnits()->end());
	std::sort(s.units.begin(), s.units.end());
	s.spotted.assign(sel->getUnitsSpottedThisTurn().begin(), sel->getUnitsSpottedThisTurn().end());
	std::sort(s.spotted.begin(), s.spotted.end());
	s.tiles.clear();
	if (tiles)
	{
		s.tiles.assign(sel->getVisibleTiles()->begin(), sel->getVisibleTiles()->end());
		std::sort(s.tiles.begin(), s.tiles.end());
	}
	const UnitFaction f = sel->getFaction();
	s.seen.clear();
	s.since.clear();
	s.snipers.clear();
	for (const auto *bu : *save->getUnits())
	{
		s.seen.push_back(bu->getVisible());
		s.since.push_back(bu->getTurnsSinceSpottedByFaction(f));
		s.snipers.push_back(bu->getTurnsLeftSpottedForSnipersByFaction(f));
	}
	s.discovered = 0;
	for (int i = 0, n = tiles ? save->getMapSizeXYZ() : 0; i < n; ++i)
	{
		const Tile *t = save->getTile(i);
		s.discovered += t->isDiscovered(O_FLOOR) + t->isDiscovered(O_WESTWALL) + t->isDiscovered(O_NORTHWALL);
	}
}

template <class T>
void walkFovDiff(const std::vector<T> &before, const std::vector<T> &after, std::vector<T> &added, std::vector<T> &removed)
{
	added.clear();
	removed.clear();
	std::set_difference(after.begin(), after.end(), before.begin(), before.end(), std::back_inserter(added));
	std::set_difference(before.begin(), before.end(), after.begin(), after.end(), std::back_inserter(removed));
}

long long walkFovNs(const std::chrono::steady_clock::time_point &from)
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count();
}

/// 0 off, 1 snapshots and time, 2 time only: the snapshots walk the whole map before the call and cool the caches, so the
/// call's time under mode 1 is an upper bound; mode 2 counts and times the same calls with nothing else in between.
int walkFovMode()
{
	static const int mode = active() ? (int)param("OXCE_AI_WALKFOVPROF", 0) : 0;
	return mode;
}

void walkFovReport()
{
	if (!walkFovProf())
	{
		return;
	}
	Log(LOG_INFO) << "[AIWALKFOV] mode=" << walkFovMode() << " walk_fov_calls=" << wfc.calls << " walk_fov_ran=" << wfc.ran
		<< " walk_fov_selected_player=" << wfc.walker[0] << " walk_fov_bot=" << wfc.walker[1] << " walk_fov_ai=" << wfc.walker[2] << " walk_fov_other=" << wfc.walker[3]
		<< " walk_fov_selected_is_walker=" << wfc.selWalker << " walk_fov_selected_other=" << wfc.selOther
		<< " walk_fov_time_us=" << wfc.nsRan / 1000 << " walk_fov_noop_time_us=" << wfc.nsNoop / 1000 << " probe_overhead_us=" << wfc.nsProbe / 1000
		<< " walk_fov_changed_visible_tiles=" << wfc.tilesCalls << " tiles_added=" << wfc.tilesAdded << " tiles_removed=" << wfc.tilesRemoved
		<< " walk_fov_new_discovered=" << wfc.discCalls << " discovered_parts=" << wfc.discTiles
		<< " walk_fov_changed_visible_units=" << wfc.unitsCalls << " units_added=" << wfc.unitsAdded << " units_removed=" << wfc.unitsRemoved
		<< " walk_fov_changed_spotted_units=" << wfc.spottedCalls << " spotted_added=" << wfc.spottedAdded
		<< " units_set_visible_hostile=" << wfc.seenHostile << " units_set_visible_other=" << wfc.seenOther
		<< " turns_since_spotted_reset=" << wfc.sinceReset << " snipers_set=" << wfc.snipersSet
		<< " added_kept_by_step_fov=" << wfc.confirmed << " added_not_kept_by_step_fov=" << wfc.notConfirmed
		<< " spotted_not_kept_by_step_fov=" << wfc.spottedNotConfirmed << " removed_back_by_step_fov=" << wfc.removedBack
		<< " step_changed_visible_units=" << wfc.stepChanged << " no_step_fov=" << wfc.noConfirm
		<< " sneakyAI=" << (Options::sneakyAI ? 1 : 0);
}

/// BOT_WALKFOV_UI_SKIP_V1 (OXCE_AI_WALKFOV_SKIP: 0 off, 1 skip, 2 shadow). The counters of both modes, and the shadow's
/// snapshots of the selected unit's sight before the call (S0) and after it (S1), compared by walkFovConfirm with the sight
/// after the step's own FOV: what the call set under the old light that the step's FOV did not set again is what mode 1 would
/// lose - spotted this turn, the seen flag (Pathfinding::isBlocked and voxelCheck read it for the player's side), turnsSinceSpotted
/// and the snipers' timer (set by whoever of the side sees the unit), a visible unit of the selected unit. A hostile the side
/// sees is in someone's visibleUnits; a neutral never is (TileEngine::calculateUnitsInFOV adds hostiles only, but sets the seen
/// flag and the timers on any faction), so for a unit nobody of the side lists the shadow asks the engine itself whether the
/// selected unit sees it now (walkFovStepSees): set again by the step's FOV is not a loss (setAgain), not seen now is.
struct WalkFovSkipCount
{
	long long calls = 0, skipped = 0, keptNotBot = 0, keptNotPlayable = 0, keptSelectedOther = 0, keptSneaky = 0;
	long long shadowCalls = 0, spottedOnly = 0, visibleOnly = 0, sinceOnly = 0, snipersOnly = 0, missing = 0, noStep = 0;
	long long setAgain = 0, setAgainNeutral = 0;
};
WalkFovSkipCount wsc;
WalkFovSnap wsS0, wsS1;
const BattleUnit *wsSel = 0;
bool wsPendingAfter = false, wsPendingConfirm = false;

int walkFovSkipMode()
{
	static const int mode = active() ? (int)param("OXCE_AI_WALKFOV_SKIP", 0) : 0;
	return mode;
}

/// The case the flag may skip: the bot plays the player's side, the call would run its FOV (playableUnitSelected), the
/// selected unit is the walker, sneakyAI is off. Anything else keeps the call and counts why.
bool walkFovSkipCase(BattlescapeGame *game, const BattleUnit *walker)
{
	SavedBattleGame *save = game->getSave();
	if (!botTurn(save))
	{
		++wsc.keptNotBot;
		return false;
	}
	if (!game->playableUnitSelected())
	{
		++wsc.keptNotPlayable;
		return false;
	}
	if (save->getSelectedUnit() != walker)
	{
		++wsc.keptSelectedOther;
		return false;
	}
	if (Options::sneakyAI)
	{
		++wsc.keptSneaky;
		return false;
	}
	return true;
}

void walkFovShadowBefore(BattlescapeGame *game, const BattleUnit *walker)
{
	if (wsPendingConfirm)
	{
		++wsc.noStep; // the previous step left think before its own FOV (it burned through the floor): mode 1 would have skipped without a replacement
		wsPendingConfirm = false;
	}
	++wsc.calls;
	wsPendingAfter = walkFovSkipCase(game, walker);
	if (!wsPendingAfter)
	{
		return;
	}
	++wsc.shadowCalls;
	wsSel = game->getSave()->getSelectedUnit();
	walkFovTake(wsS0, game->getSave(), game->getSave()->getSelectedUnit(), false);
}

void walkFovShadowAfter(BattlescapeGame *game)
{
	if (!wsPendingAfter)
	{
		return;
	}
	wsPendingAfter = false;
	walkFovTake(wsS1, game->getSave(), game->getSave()->getSelectedUnit(), false);
	wsPendingConfirm = true;
}

/// Does the selected unit see bu now, under the light after the step, the way the step's FOV decides it (TileEngine::
/// calculateUnitsInFOV with the event on its own tile: every unit, the view sector, then TileEngine::visible)? Reads only:
/// visible() works on locals and the visibility script takes const units.
bool walkFovStepSees(SavedBattleGame *save, BattleUnit *sel, BattleUnit *bu)
{
	if (bu->isOut() || bu->getId() == sel->getId())
	{
		return false;
	}
	const bool turret = Options::strafe && sel->getTurretType() > -1;
	const int size = bu->getArmor()->getSize();
	for (int x = 0; x < size; ++x)
	{
		for (int y = 0; y < size; ++y)
		{
			const Position p = bu->getPosition() + Position(x, y, 0);
			if (sel->checkViewSector(p, turret) && save->getTileEngine()->visible(sel, save->getTile(p)))
			{
				return true;
			}
		}
	}
	return false;
}

void walkFovShadowConfirm(BattlescapeGame *game)
{
	if (!wsPendingConfirm)
	{
		return;
	}
	wsPendingConfirm = false;
	SavedBattleGame *save = game->getSave();
	BattleUnit *sel = save->getSelectedUnit();
	if (sel != wsSel)
	{
		++wsc.noStep;
		return;
	}
	// the selected unit's sight after the step's FOV, and everything its side sees now: the seen flag, turnsSinceSpotted and
	// the snipers' timer are set by whoever of the side sees the unit, so only a unit nobody of the side sees is lost
	std::vector<const BattleUnit *> now(sel->getVisibleUnits()->begin(), sel->getVisibleUnits()->end());
	std::sort(now.begin(), now.end());
	std::vector<const BattleUnit *> side;
	for (auto *bu : *save->getUnits())
	{
		if (bu->getFaction() == sel->getFaction() && !bu->isOut())
		{
			side.insert(side.end(), bu->getVisibleUnits()->begin(), bu->getVisibleUnits()->end());
		}
	}
	std::sort(side.begin(), side.end());
	std::vector<const BattleUnit *> added, gone;
	walkFovDiff(wsS0.units, wsS1.units, added, gone);
	for (const auto *u : added)
	{
		wsc.missing += !std::binary_search(now.begin(), now.end(), u);
	}
	walkFovDiff(wsS0.spotted, wsS1.spotted, added, gone);
	for (const auto *u : added)
	{
		wsc.spottedOnly += !std::binary_search(now.begin(), now.end(), u);
	}
	const auto &units = *save->getUnits();
	for (size_t i = 0; i < units.size() && i < wsS0.seen.size() && i < wsS1.seen.size(); ++i)
	{
		if (std::binary_search(side.begin(), side.end(), units[i]))
		{
			continue;
		}
		const bool seenSet = !wsS0.seen[i] && wsS1.seen[i];
		const bool sinceSet = wsS0.since[i] != wsS1.since[i];
		const bool snipersSet = wsS0.snipers[i] != wsS1.snipers[i];
		if (!(seenSet || sinceSet || snipersSet))
		{
			continue;
		}
		if (walkFovStepSees(save, sel, units[i]))
		{
			++wsc.setAgain; // the step's FOV set the same under the new light (a neutral, or a hostile seen but listed by nobody)
			wsc.setAgainNeutral += units[i]->getFaction() == FACTION_NEUTRAL;
			continue;
		}
		wsc.visibleOnly += seenSet;
		wsc.sinceOnly += sinceSet;
		wsc.snipersOnly += snipersSet;
	}
}

void walkFovSkipReport()
{
	if (walkFovSkipMode() == 0)
	{
		return;
	}
	Log(LOG_INFO) << "[AIWALKFOVSKIP] mode=" << walkFovSkipMode() << " calls=" << wsc.calls << " skipped=" << wsc.skipped
		<< " kept_not_bot=" << wsc.keptNotBot << " kept_not_playable=" << wsc.keptNotPlayable << " kept_selected_other=" << wsc.keptSelectedOther << " kept_sneaky=" << wsc.keptSneaky
		<< " shadow_calls=" << wsc.shadowCalls << " prelight_spotted_only=" << wsc.spottedOnly << " prelight_visible_only=" << wsc.visibleOnly
		<< " prelight_turnsSinceSpotted_only=" << wsc.sinceOnly << " prelight_snipers_only=" << wsc.snipersOnly
		<< " postlight_missing_prelight_unit=" << wsc.missing << " shadow_no_step_fov=" << wsc.noStep
		<< " prelight_set_again_by_step=" << wsc.setAgain << " prelight_set_again_neutral=" << wsc.setAgainNeutral
		<< " sneakyAI=" << (Options::sneakyAI ? 1 : 0);
}

}

bool walkFovProf()
{
	return walkFovMode() > 0;
}

void walkFovBefore(BattlescapeGame *game, const BattleUnit *walker)
{
	if (walkFovSkipMode() == 2)
	{
		walkFovShadowBefore(game, walker);
	}
	if (!walkFovProf())
	{
		return;
	}
	SavedBattleGame *save = game->getSave();
	if (wfPendingConfirm)
	{
		++wfc.noConfirm; // the previous step left think before its own FOV (it burned through the floor)
		wfPendingConfirm = false;
	}
	++wfc.calls;
	const bool playerSide = save->getSide() == FACTION_PLAYER;
	++wfc.walker[walker->getFaction() == FACTION_PLAYER ? (playerSide ? (bot() ? 1 : 0) : 3) : (playerSide ? 3 : 2)];
	wfSel = save->getSelectedUnit();
	wfRan = game->playableUnitSelected(); // otherwise updateSoldierInfo leaves before its calculateFOV
	if (wfRan)
	{
		++(wfSel == walker ? wfc.selWalker : wfc.selOther);
		if (walkFovMode() == 1)
		{
			const auto t0 = std::chrono::steady_clock::now();
			walkFovTake(wfS0, save, save->getSelectedUnit());
			wfc.nsProbe += walkFovNs(t0);
		}
	}
	wfPendingAfter = true;
	wfMark = std::chrono::steady_clock::now();
}

void walkFovAfter(BattlescapeGame *game, const BattleUnit *)
{
	const long long ns = wfPendingAfter ? walkFovNs(wfMark) : 0; // the call's time, before the shadow's snapshot
	if (walkFovSkipMode() == 2)
	{
		walkFovShadowAfter(game);
	}
	if (!walkFovProf() || !wfPendingAfter)
	{
		return;
	}
	wfPendingAfter = false;
	if (!wfRan)
	{
		wfc.nsNoop += ns;
		return;
	}
	++wfc.ran;
	wfc.nsRan += ns;
	if (walkFovMode() != 1)
	{
		return;
	}
	SavedBattleGame *save = game->getSave();
	const auto t0 = std::chrono::steady_clock::now();
	walkFovTake(wfS1, save, save->getSelectedUnit());
	std::vector<const Tile *> tAdded, tRemoved;
	walkFovDiff(wfS0.tiles, wfS1.tiles, tAdded, tRemoved);
	if (!tAdded.empty() || !tRemoved.empty())
	{
		++wfc.tilesCalls;
		wfc.tilesAdded += tAdded.size();
		wfc.tilesRemoved += tRemoved.size();
	}
	if (wfS1.discovered > wfS0.discovered)
	{
		++wfc.discCalls;
		wfc.discTiles += wfS1.discovered - wfS0.discovered;
	}
	walkFovDiff(wfS0.units, wfS1.units, wfAdded, wfRemoved);
	if (!wfAdded.empty() || !wfRemoved.empty())
	{
		++wfc.unitsCalls;
		wfc.unitsAdded += wfAdded.size();
		wfc.unitsRemoved += wfRemoved.size();
	}
	std::vector<const BattleUnit *> gone;
	walkFovDiff(wfS0.spotted, wfS1.spotted, wfSpotted, gone);
	if (!wfSpotted.empty())
	{
		++wfc.spottedCalls;
		wfc.spottedAdded += wfSpotted.size();
	}
	const auto &units = *save->getUnits();
	for (size_t i = 0; i < wfS0.seen.size() && i < wfS1.seen.size() && i < units.size(); ++i)
	{
		if (!wfS0.seen[i] && wfS1.seen[i])
		{
			++(units[i]->getFaction() == FACTION_HOSTILE ? wfc.seenHostile : wfc.seenOther);
		}
		wfc.sinceReset += wfS0.since[i] != wfS1.since[i];
		wfc.snipersSet += wfS0.snipers[i] != wfS1.snipers[i];
	}
	wfc.nsProbe += walkFovNs(t0);
	wfPendingConfirm = true;
}

void walkFovConfirm(BattlescapeGame *game, const BattleUnit *)
{
	if (walkFovSkipMode() == 2)
	{
		walkFovShadowConfirm(game);
	}
	if (!walkFovProf() || !wfPendingConfirm)
	{
		return;
	}
	wfPendingConfirm = false;
	BattleUnit *sel = game->getSave()->getSelectedUnit();
	if (sel != wfSel)
	{
		++wfc.noConfirm;
		return;
	}
	const auto t0 = std::chrono::steady_clock::now();
	std::vector<const BattleUnit *> now(sel->getVisibleUnits()->begin(), sel->getVisibleUnits()->end());
	std::sort(now.begin(), now.end());
	for (const auto *u : wfAdded)
	{
		++(std::binary_search(now.begin(), now.end(), u) ? wfc.confirmed : wfc.notConfirmed);
	}
	for (const auto *u : wfSpotted)
	{
		wfc.spottedNotConfirmed += !std::binary_search(now.begin(), now.end(), u);
	}
	for (const auto *u : wfRemoved)
	{
		wfc.removedBack += std::binary_search(now.begin(), now.end(), u);
	}
	wfc.stepChanged += now != wfS0.units;
	wfc.nsProbe += walkFovNs(t0);
}

int walkFovSkip()
{
	return walkFovSkipMode();
}

bool walkFovKeep(BattlescapeGame *game, const BattleUnit *walker)
{
	if (walkFovSkipMode() != 1)
	{
		return true;
	}
	++wsc.calls;
	if (!walkFovSkipCase(game, walker))
	{
		return true;
	}
	++wsc.skipped;
	return false;
}

void propose(const BattleUnit *unit, char slot, const char *source, int score, const BattleAction &action)
{
	if (!record() || pending.unit != unit->getId())
	{
		return;
	}
	Proposal p;
	p.slot = slot;
	p.src = source;
	p.score = score;
	p.type = action.type;
	p.to = action.target;
	p.weapon = action.weapon ? action.weapon->getRules()->getType() : std::string();
	p.rec = recordNo;
	pending.proposals.push_back(p);
	slotOf[unit->getId()][slot] = p;
}

void chosen(const BattleUnit *unit, char slot)
{
	if (record() && pending.unit == unit->getId())
	{
		pending.slot = slot;
	}
}

void modeOdds(const BattleUnit *unit, int patrol, int ambush, int combat, int escape, int roll, int mode)
{
	if (!record() || pending.unit != unit->getId())
	{
		return;
	}
	std::ostringstream s;
	s << "{\"p\":" << patrol << ",\"a\":" << ambush << ",\"c\":" << combat << ",\"e\":" << escape << ",\"roll\":" << roll << ",\"mode\":" << mode << "}";
	pending.odds.push_back(s.str());
}

void traceTile(const BattleUnit *unit, const char *what, const Position &pos, int score)
{
	hypoScore(what, pos, score);
	if (pending.trace && pending.unit == unit->getId())
	{
		std::ostringstream s;
		s << "[" << pos.x << "," << pos.y << "," << pos.z << "," << score << "]";
		pending.traced[what].push_back(s.str());
	}
}

namespace { void logPatrolPath(SavedBattleGame *save, BattleUnit *unit, bool pushed); }

void walkPlanned(SavedBattleGame *save, BattleUnit *unit, bool pushed, bool item)
{
	if (record() && exec.unit == unit->getId())
	{
		exec.walk = pushed ? 1 : 0;
		exec.item = item;
		if (exec.krWatch && pushed)
		{
			exec.trail.push_back("walk.first d" + std::to_string(save->getPathfinding()->getStartDirection()));
		}
		if (exec.patrol)
		{
			exec.patrol = false;
			logPatrolPath(save, unit, pushed);
		}
	}
}

void sideEnds(SavedBattleGame *save)
{
	if (record())
	{
		flushExec(save);
	}
	fairSaveCheck(save);
	// endTurn comes back here after each explosion at the turn's end: the snapshot is the first call's
	if (attrib() && !(fxArmed && fxSide == (int)save->getSide() && fxTurn == save->getTurn()))
	{
		fxStart(save); // none of the side's units decided this turn
		fxSide = (int)save->getSide();
		fxTurn = save->getTurn();
		fxArmed = true;
		fxTake(save);
	}
	if (knownOccupantPath())
	{
		// KNOWN_OCCUPANT_PATH_V1: the last enemy's target is no longer blocked for its paths outside its decisions
		save->getPathfinding()->setKnownOccupant(0, 0);
	}
}

void turnStage(SavedBattleGame *save, const char *stage)
{
	fxStage(save, stage);
}

namespace
{

std::string hex(uint64_t v)
{
	std::ostringstream s;
	s << std::hex << v;
	return s.str();
}

std::string pos(Position p)
{
	std::ostringstream s;
	s << "[" << p.x << "," << p.y << "," << p.z << "]";
	return s.str();
}

/// Item types are plain STR_ names, but the record is JSON: keep it so whatever a mod calls its items.
std::string quoted(const std::string &text)
{
	std::string out = "\"";
	for (char c : text)
	{
		if (c == '"' || c == '\\')
			out += '\\';
		if ((unsigned char)c >= 0x20)
			out += c;
	}
	return out + "\"";
}

/// Would the walk's reserve check let a step of tu, energy go (BattlescapeGame::checkReservedTU as UnitWalkBState calls it)?
/// Asked with justChecking, which has no side effects; for the player's side that skips one shortcut of the real call -
/// a reserve the unit cannot pay at all reserves nothing - so it is put back here.
bool reserveLets(SavedBattleGame *save, BattleUnit *unit, int tu, int energy)
{
	BattlescapeGame *game = save->getBattleGame();
	if (save->getSide() == FACTION_HOSTILE) return game->checkReservedTU(unit, tu, energy, true);
	return !game->checkReservedTU(unit, 0, 0, true) || game->checkReservedTU(unit, tu, energy, true);
}

/// A Pathfinding of the probe's own: the battle's one holds the path the walk is about to take.
Pathfinding *probePathfinding(SavedBattleGame *save)
{
	static std::unique_ptr<Pathfinding> probe;
	static const SavedBattleGame *probeSave = nullptr;
	static Position probeSize;
	const Position mapSize(save->getMapSizeX(), save->getMapSizeY(), save->getMapSizeZ());
	if (!probe || probeSave != save || probeSize != mapSize) // a new battle may get the old one's address
	{
		probe.reset(new Pathfinding(save));
		probeSave = save;
		probeSize = mapSize;
	}
	return probe.get();
}

/// The walk's path as the battle's Pathfinding holds it: its cost, its first step, and what stops that step.
struct FirstStep
{
	int cost = -1, dir = -1, tu = -1, en = -1, stand = 0;
	Position to;
	std::string stop = "none";
};

/// What stops the first step of the walk the battle's Pathfinding holds - UnitWalkBState's checks in its order.
FirstStep firstStep(SavedBattleGame *save, BattleUnit *unit, BattleActionMove bam, bool pushed)
{
	Pathfinding *pf = save->getPathfinding();
	const std::vector<int> &path = pf->getPath();
	FirstStep s;
	s.to = unit->getPosition();
	if (pushed)
	{
		s.cost = 0;
		Position p = unit->getPosition();
		for (auto it = path.rbegin(); it != path.rend(); ++it) // paths are stored in reverse order
		{
			PathfindingStep r = pf->getTUCost(p, *it, unit, nullptr, bam);
			if (it == path.rbegin())
			{
				s.dir = *it;
				s.tu = r.cost.time;
				s.en = r.cost.energy;
				s.to = r.pos;
			}
			s.cost += r.cost.time;
			p = r.pos;
		}
	}

	// a kneeling unit stands up first, and that TU is gone before the step
	const int tu = unit->getTimeUnits(), energy = unit->getEnergy();
	const bool kneel = unit->isKneeled();
	s.stand = kneel ? unit->getKneelUpCost() : 0;
	if (!pushed)
		s.stop = "nopath";
	else if (kneel && !(unit->getArmor()->allowsKneeling(unit->getType() == "SOLDIER") && !unit->isFloating() && reserveLets(save, unit, s.stand, 0)))
		s.stop = "kneel";
	else if (s.tu == Pathfinding::INVALID_MOVE_COST)
		s.stop = "invalid";
	else if (s.tu > tu - s.stand)
		s.stop = "tu";
	else if (s.en > energy)
		s.stop = "energy";
	else if (!reserveLets(save, unit, s.tu + s.stand, s.en))
		s.stop = "reserve";
	else
	{
		const int size = unit->getArmor()->getSize() - 1;
		for (int x = size; x >= 0 && s.stop == "none"; --x)
		{
			for (int y = size; y >= 0 && s.stop == "none"; --y)
			{
				const Tile *t = save->getTile(s.to + Position(x, y, 0));
				const BattleUnit *other = t ? t->getOverlappingUnit(save, TUO_IGNORE_SMALL) : nullptr;
				if (other && other != unit) s.stop = "occupied";
			}
		}
	}
	return s;
}

/// The cheapest step to a neighbouring tile by energy, other units aside (ENERGY_PATROL_END_V2): the game's step cost in
/// all 10 directions with the walk's move type, with the other units lifted off the tiles around for the count and put
/// straight back - they are a passing obstacle, the terrain, the stairs and the unit's size are not.
/// (getTUCost and all it calls are const, and it runs on the probe's own Pathfinding; the only thing touched is the
/// lifted units, and LiftUnits puts them back on any way out of the block.) snEn -1 - no such step, snN - how many.
void staticStep(SavedBattleGame *save, BattleUnit *unit, BattleActionMove bam, int &snEn, int &snN)
{
	Pathfinding *probe = probePathfinding(save);
	const Position from = unit->getPosition();
	snEn = -1;
	snN = 0;
	struct LiftUnits
	{
		std::vector<std::pair<Tile*, BattleUnit*>> lifted;
		~LiftUnits() { for (const auto &l : lifted) l.first->setUnit(l.second); }
	} lift;
	const int big = unit->getArmor()->getSize() - 1; // the box covers the footprint of a large unit and its neighbours
	for (int z = from.z - 2; z <= from.z + 1; ++z)
		for (int x = from.x - 1; x <= from.x + big + 1; ++x)
			for (int y = from.y - 1; y <= from.y + big + 1; ++y)
			{
				Tile *t = save->getTile(Position(x, y, z));
				if (t && t->getUnit() && t->getUnit() != unit)
				{
					lift.lifted.push_back({ t, t->getUnit() });
					t->setUnit(nullptr);
				}
			}
	for (int dir = 0; dir <= Pathfinding::DIR_DOWN; ++dir)
	{
		const PathfindingStep r = probe->getTUCost(from, dir, unit, nullptr, bam);
		if (r.cost.time >= Pathfinding::INVALID_MOVE_COST || r.pos == from) continue;
		++snN;
		if (snEn < 0 || r.cost.energy < snEn) snEn = r.cost.energy;
	}
}

/// [AIPATROL] (plan V2, L0-B): a patrol walk to its node - the path the game found, what stops its first step, and with
/// OXCE_AI_RECORD_PATH=2, when it is stopped, the tiles in reach that get closest to the node. The costs come from a
/// Pathfinding of the probe's own: the battle's one holds the path the walk is about to take.
void logPatrolPath(SavedBattleGame *save, BattleUnit *unit, bool pushed)
{
	Pathfinding *probe = probePathfinding(save);
	const BattleActionMove bam = (BattleActionMove)exec.bam;
	const Position from = unit->getPosition();
	const std::vector<int> &path = save->getPathfinding()->getPath();

	const FirstStep step = firstStep(save, unit, bam, pushed);
	const int cost = step.cost, firstDir = step.dir, firstTu = step.tu, firstEn = step.en, stand = step.stand;
	const Position firstTo = step.to;
	const std::string &stop = step.stop;
	const int tu = unit->getTimeUnits(), energy = unit->getEnergy();
	const bool kneel = unit->isKneeled();

	std::ostringstream line;
	line << "[AIPATROL] {\"v\":3,\"rec\":" << exec.rec << ",\"unit\":" << unit->getId() << ",\"pos\":" << pos(from) << ",\"to\":" << pos(exec.target)
		<< ",\"bam\":" << exec.bam << (exec.item ? ",\"item\":1" : "") << ",\"pushed\":" << (pushed ? 1 : 0) << ",\"len\":" << (pushed ? (int)path.size() : 0) << ",\"cost\":" << cost
		<< ",\"first\":";
	if (pushed)
		line << "{\"dir\":" << firstDir << ",\"tu\":" << firstTu << ",\"en\":" << firstEn << ",\"to\":" << pos(firstTo) << "}";
	else
		line << "null";
	// how many TU the reserve leaves for a move: the largest step it lets go (the check only gets harder with more TU)
	int lo = -1, hi = tu;
	while (lo < hi)
	{
		const int mid = (lo + hi + 1) / 2;
		if (reserveLets(save, unit, mid, 0)) lo = mid; else hi = mid - 1;
	}
	// the TU a reaction shot costs: a snap shot with the weapon TileEngine::determineReactionType takes
	int snap = -1;
	if (BattleItem *w = unit->getMainHandWeapon(unit->getFaction() != FACTION_PLAYER, true))
	{
		if (w->getRules()->getBattleType() == BT_FIREARM)
		{
			const BattleActionCost c(BA_SNAPSHOT, unit, w);
			if (c.Time > 0) snap = c.Time;
		}
	}
	int snEn, snN;
	staticStep(save, unit, bam, snEn, snN);
	AIModule *ai = unit->getAIModule();
	line << ",\"sn_en\":" << snEn << ",\"sn_n\":" << snN;
	line << ",\"tu\":" << tu << ",\"energy\":" << energy << ",\"kneel\":" << (kneel ? 1 : 0)
		<< ",\"reserve\":" << (pushed && firstTu != Pathfinding::INVALID_MOVE_COST ? (reserveLets(save, unit, firstTu + stand, firstEn) ? 1 : 0) : -1)
		<< ",\"free\":" << lo << ",\"reserved\":" << (lo < 0 ? tu : tu - lo)
		<< ",\"rmode\":" << (ai && save->getSide() == FACTION_HOSTILE ? (int)ai->getReserveMode() : (int)save->getTUReserved())
		<< ",\"after\":" << (pushed && firstTu != Pathfinding::INVALID_MOVE_COST ? tu - stand - firstTu : -1) << ",\"snap\":" << snap
		<< ",\"known\":" << exec.known << ",\"seen\":" << exec.seen << ",\"lof\":" << exec.lof << ",\"lof_tu\":" << exec.lofTu
		<< ",\"stop\":\"" << stop << "\",\"nreach\":" << exec.reach.size();
	// the forensic fields (OXCE_AI_RECORD_PATH=2 only): up to 17 full A* of the probe's own Pathfinding per stopped walk, a
	// quarter of the station battle (docs/research/ai-path-audit-2026-10-01.md, п. 11); mode 1 ends the line here
	if (stop != "none" && param("OXCE_AI_RECORD_PATH", 0) >= 2)
	{
		// the tiles in reach nearest to the node, and how far each still is from it by path
		const int before = probe->pathCost(unit, from, exec.target, bam);
		std::vector<std::pair<int, size_t>> near;
		for (size_t i = 0; i < exec.reach.size(); ++i)
		{
			const Position d = exec.reach[i].first - exec.target;
			near.push_back({ d.x * d.x + d.y * d.y + 4 * d.z * d.z, i });
		}
		std::sort(near.begin(), near.end());
		if (near.size() > 16) near.resize(16);
		struct Best { int i = -1, after = -1, reach = 0; bool ok = false; };
		Best best, bestOk;
		for (const auto &n : near)
		{
			const auto &r = exec.reach[n.second];
			const int after = probe->pathCost(unit, r.first, exec.target, bam);
			if (after < 0) continue;
			const bool ok = reserveLets(save, unit, r.second, 0);
			auto better = [&](const Best &b) { return b.i < 0 || after < b.after || (after == b.after && r.second < b.reach); };
			if (better(best)) best = { (int)n.second, after, r.second, ok };
			if (ok && better(bestOk)) bestOk = { (int)n.second, after, r.second, ok };
		}
		auto put = [&](const Best &b) {
			if (b.i < 0) { line << "null"; return; }
			line << "{\"to\":" << pos(exec.reach[b.i].first) << ",\"reach\":" << b.reach << ",\"after\":" << b.after << ",\"reserve\":" << (b.ok ? 1 : 0) << "}";
		};
		line << ",\"before\":" << before << ",\"best\":";
		put(best);
		line << ",\"best_ok\":";
		put(bestOk);
	}
	line << "}";
	Log(LOG_INFO) << line.str();
}

bool attackType(int type)
{
	return type == BA_AUTOSHOT || type == BA_SNAPSHOT || type == BA_AIMEDSHOT || type == BA_HIT || type == BA_THROW
		|| type == BA_LAUNCH || type == BA_MINDCONTROL || type == BA_PANIC || type == BA_USE;
}

/// What an attack aims at (docs/AI_DECISION_RECORD.md): an enemy the unit knows of or one it does not, a friend, a body,
/// the tile its side last saw an enemy on, a door, a wall or object, or a bare tile. A launch aims at its last waypoint.
std::string targetKind(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action)
{
	const Position at = action.type == BA_LAUNCH && !action.waypoints.empty() ? action.waypoints.back() : action.target;
	Tile *tile = save->getTile(at);
	if (!tile)
		return "none";
	if (const BattleUnit *bu = tile->getUnit())
	{
		if (bu == unit)
			return "self";
		if (bu->isOut())
			return "down";
		if (bu->getFaction() == unit->getFaction())
			return "friend";
		const auto &seen = *unit->getVisibleUnits();
		const bool known = std::find(seen.begin(), seen.end(), bu) != seen.end()
			|| bu->getTurnsSinceSpottedByFaction(unit->getFaction()) <= unit->getIntelligence();
		return known ? "enemy" : "enemy_unknown";
	}
	if (lastSeenAt((int)unit->getFaction(), at))
		return "last_seen";
	bool door = false, solid = false;
	for (TilePart part : { O_WESTWALL, O_NORTHWALL, O_OBJECT })
	{
		if (const MapData *md = tile->getMapData(part))
		{
			door = door || md->isDoor() || md->isUFODoor();
			solid = true;
		}
	}
	return door ? "door" : solid ? "terrain" : "tile";
}

/// The OXCE_AI_* switches of the run, sorted, but the battle's own (seed, mission, campaign), the recording's and the machine's
/// paths: the bench's configuration.
const std::string &cfgText()
{
	static const std::string text = []
	{
		static const std::set<std::string> skip = { "OXCE_AI_SEED", "OXCE_AI_RECORD", "OXCE_AI_TRACE_DECISION", "OXCE_AI_PROBE_SAVE",
			"OXCE_AI_BUILD", "OXCE_AI_KEEP_DECIDE", "OXCE_AI_MISSION", "OXCE_AI_CAMPAIGN", "OXCE_AI_EXE", "OXCE_AI_GAME", "OXCE_AI_WORK", "OXCE_AI_RECORD_PATH",
			"OXCE_AI_FAST", "OXCE_AI_LIGHTSKIP", "OXCE_AI_PATHPROF", "OXCE_AI_AMBUSHPROF", "OXCE_AI_ESCAPEPROF", "OXCE_AI_RECORD_REUSE",
			"OXCE_AI_AMBUSH_MEMO", "OXCE_AI_ESCAPE_REACH_FIRST", "OXCE_AI_WALKFOVPROF", "OXCE_AI_WALKFOV_SKIP", "OXCE_AI_BLAST_PROBE" }; // the fast mode, the light skip, the profiles, the record's reuse, the ambush memo, the escape order and the display's FOV skip change what is computed, not how the bench plays
		std::vector<std::string> vars;
		for (char **e = PROBE_ENVIRON; e && *e; ++e)
		{
			const std::string v = *e;
			const std::string name = v.substr(0, v.find('='));
			if (v.compare(0, 8, "OXCE_AI_") == 0 && !skip.count(name) && (harness() || !play() || ai3Env(name.c_str())))
			{
				vars.push_back(harness() || !play() ? v : name + "=" + ai3Env(name.c_str()));
			}
		}
		if (!harness() && play())
		{
			for (const auto &f : AI3_PROFILE)
			{
				const std::string name = f.name;
				if (!skip.count(name) && !getenv(f.name))
					vars.push_back(name + "=" + f.value);
			}
		}
		// clean2: the correctness fixes are compiled in, not read from the environment (clean1's and P0-D SECOND_PASS)
		vars.push_back("OXCE_AI_CLEAN2_FIXES=ASTAR_COST,COUNTER,ESCAPE_SIGN,PANIC_TURN,POSTWALK,SECOND_PASS,STALE_ESCAPE,UPSTREAM_SPOT,UPSTREAM_VIS");
		std::sort(vars.begin(), vars.end());
		std::string out;
		for (const auto &v : vars)
		{
			const size_t eq = v.find('=');
			out += (out.empty() ? "" : ",") + quoted(v.substr(0, eq)) + ":" + quoted(eq == std::string::npos ? std::string() : v.substr(eq + 1));
		}
		return out;
	}();
	return text;
}

uint64_t cfgHash()
{
	static const uint64_t h = [] { StateHash s; s.text(cfgText()); return s.h; }();
	return h;
}

std::string jlist(const std::vector<std::string> &items, bool quote)
{
	std::string out;
	for (const auto &i : items)
	{
		out += (out.empty() ? "" : ",") + (quote ? quoted(i) : i);
	}
	return "[" + out + "]";
}

void writeRecord(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action, uint64_t hashUnits, uint64_t hashItems,
	uint64_t hashOrder, uint64_t hashMap, uint64_t hashRng)
{
	if (pending.unit != unit->getId())
	{
		Log(LOG_INFO) << "[AIPROBE] record: no candidates for unit " << unit->getId();
		return;
	}
	if (!headWritten)
	{
		headWritten = true;
		Log(LOG_INFO) << "[AIRECHEAD] {\"v\":1,\"gen\":\"" << ENGINE_GEN << "\",\"cfg\":\"" << hex(cfgHash()) << "\",\"seed\":" << battleSeed()
			<< ",\"env\":{" << cfgText() << "}}";
	}
	const AiCandidates::Set &set = pending.set;
	if (movesWritten.insert(set.movesHash).second)
	{
		std::ostringstream moves;
		for (const auto &m : set.moves)
		{
			moves << (moves.tellp() > 0 ? ";" : "") << m.tile.x << "." << m.tile.y << "." << m.tile.z << ":" << m.tu;
		}
		Log(LOG_INFO) << "[AICAND] moves=" << hex(set.movesHash) << " unit=" << unit->getId() << " list=" << moves.str();
	}
	// the other actions with their chances: stored once per battle too, under the hash of the text
	std::ostringstream acts;
	for (const auto &c : set.acts)
	{
		acts << (acts.tellp() > 0 ? "," : "") << "{\"id\":\"" << hex(c.id) << "\",\"k\":\"" << (char)c.kind << "\",\"t\":" << c.type
			<< ",\"to\":" << pos(c.tile) << ",\"tu\":" << c.tu;
		if (c.kind == AiCandidates::ATTACK)
		{
			acts << ",\"u\":" << c.target << ",\"w\":" << quoted(c.weapon) << ",\"p\":" << c.chance << ",\"lof\":" << c.lof << ",\"d\":" << c.dist;
		}
		acts << "}";
	}
	StateHash actsHash;
	actsHash.text(acts.str());
	if (actsWritten.insert(actsHash.h).second)
	{
		Log(LOG_INFO) << "[AICAND] acts=" << hex(actsHash.h) << " unit=" << unit->getId() << " list=[" << acts.str() << "]";
	}
	if (save->getTurn() != orderTurn || save->getSide() != orderSide)
	{
		orderTurn = save->getTurn();
		orderSide = save->getSide();
		orderOf.clear();
	}
	const int order = orderOf.emplace(unit->getId(), (int)orderOf.size()).first->second;

	AiCandidates::Kind kind;
	const uint64_t chosen = AiCandidates::chosenId(save, unit, action, &kind);
	bool in = false;
	for (const auto *list : { &set.acts, &set.moves })
	{
		for (const auto &c : *list)
		{
			in = in || c.id == chosen;
		}
	}
	// a choice out of the list still has to have a known kind: a walk to a tile the AI picked beyond this turn's reach,
	// a step onto a neighbour's tile, an attack whose target the record names
	std::string exp = in ? "cand" : "none";
	const std::string tk = attackType(action.type) ? targetKind(save, unit, action) : std::string();
	if (!in && kind == AiCandidates::MOVE)
	{
		const Position p = unit->getPosition(), to = action.target;
		const Tile *t = save->getTile(to);
		if (std::max(std::abs(to.x - p.x), std::abs(to.y - p.y)) <= 1 && std::abs(to.z - p.z) <= 1 && t && t->getUnit() && t->getUnit() != unit)
		{
			exp = "occupied";
		}
		else
		{
			kind = AiCandidates::MOVE_TO_AI_POINT;
			exp = "ai_point";
		}
	}
	else if (!in && kind == AiCandidates::ATTACK)
	{
		exp = "target";
	}

	// the slot the action came from and the rule that filled it (maybe in an earlier decision: a slot is kept)
	const AIModule *ai = unit->getAIModule();
	const int mode = ai ? ai->getAIMode() : -1;
	char slot = pending.slot;
	if (!slot && mode >= AI_PATROL && mode <= AI_ESCAPE)
	{
		slot = "paxe"[mode];
	}
	const char look = slot == 'l' ? 'x' : slot;
	const Proposal *src = nullptr;
	auto of = slotOf.find(unit->getId());
	if (of != slotOf.end() && of->second.count(look))
	{
		src = &of->second[look];
		// a rule of an earlier decision whose action is not the one taken: the slot was emptied since; but a walk to the unit's
		// own tile became BA_NONE on the way (walk.self) and still is that rule's
		const bool self = action.type == BA_NONE && src->type == BA_WALK
			&& std::find(pending.trail.begin(), pending.trail.end(), std::string("walk.self")) != pending.trail.end();
		if (src->rec < recordNo && src->type != action.type && !self && !(attackType(src->type) && attackType(action.type)))
			src = nullptr;
	}
	std::vector<std::string> props;
	for (const auto &p : pending.proposals)
	{
		std::ostringstream s;
		s << "{\"s\":\"" << p.slot << "\",\"src\":" << quoted(p.src) << ",\"sc\":";
		if (p.score == INT_MIN) s << "null"; else s << p.score;
		s << ",\"t\":" << p.type << ",\"to\":" << pos(p.to) << ",\"w\":" << quoted(p.weapon) << "}";
		props.push_back(s.str());
	}
	const std::string trail = jlist(pending.trail, true);
	decisionSource[unit->getId()] = src ? src->src : std::string("?");
	tally(unit, in ? "rec.in" : (std::string("rec.out.") + (char)kind + std::to_string((int)action.type)).c_str());

	const int rec = recordNo++;
	std::ostringstream line;
	line << "[AIREC] {\"v\":1,\"gen\":\"" << ENGINE_GEN << "\",\"cfg\":\"" << hex(cfgHash()) << "\",\"seed\":" << battleSeed() << ",\"rec\":" << rec
		<< ",\"turn\":" << save->getTurn() << ",\"side\":" << (int)save->getSide() << ",\"unit\":" << unit->getId() << ",\"order\":" << order
		<< ",\"n\":" << action.number
		<< ",\"state\":{\"pos\":" << pos(pending.pos) << ",\"dir\":" << pending.dir << ",\"tu\":" << pending.tu
		<< ",\"hp\":" << pending.hp << ",\"stun\":" << pending.stun << ",\"morale\":" << pending.morale << ",\"kneel\":" << (pending.kneel ? 1 : 0)
		<< ",\"h\":{\"u\":\"" << hex(hashUnits) << "\",\"i\":\"" << hex(hashItems) << "\",\"o\":\"" << hex(hashOrder) << "\",\"m\":\"" << hex(hashMap)
		<< "\",\"r0\":\"" << hex(rngBefore) << "\",\"r\":\"" << hex(hashRng) << "\",\"a0\":\"" << hex(aiBefore) << "\"}"
		<< ",\"state_id\":\"" << hex(hashUnits ^ hashMap) << "\"}"
		<< ",\"cand\":{\"n\":" << set.count() << ",\"set\":\"" << hex(set.setHash) << "\",\"order\":\"" << hex(set.orderHash)
		<< "\",\"moves\":\"" << hex(set.movesHash) << "\",\"nmoves\":" << set.moves.size() << ",\"acts\":\"" << hex(actsHash.h)
		<< "\",\"nacts\":" << set.acts.size() << ",\"rng\":" << (pending.rngTouched ? 1 : 0) << "}"
		<< ",\"base\":{\"id\":\"" << hex(chosen) << "\",\"k\":\"" << (char)kind << "\",\"in\":" << (in ? 1 : 0) << ",\"exp\":\"" << exp << "\""
		<< ",\"tk\":" << (tk.empty() ? std::string("null") : quoted(tk)) << ",\"t\":" << (int)action.type
		<< ",\"to\":" << pos(action.target) << ",\"w\":" << quoted(action.weapon ? action.weapon->getRules()->getType() : std::string())
		<< ",\"run\":" << (action.run ? 1 : 0) << ",\"mode\":" << mode << ",\"slot\":";
	if (slot) line << "\"" << slot << "\""; else line << "null";
	// RETHINK is the AI's own meta-action (think again next frame), no rule proposes it
	line << ",\"src\":" << (src ? quoted(src->src) : action.type == BA_RETHINK ? std::string("\"rethink\"") : std::string("null"))
		<< ",\"src_rec\":" << (src ? std::to_string(src->rec) : std::string("null"))
		<< ",\"score\":" << (src && src->score != INT_MIN ? std::to_string(src->score) : std::string("null"))
		<< ",\"reason\":{\"trail\":" << trail << ",\"odds\":" << jlist(pending.odds, false) << ",\"props\":" << jlist(props, false) << "}}"
		<< ",\"rule\":null}";
	Log(LOG_INFO) << line.str();
	blastDecision(save, unit, action, rec);
	// AI2-A: the direct attack that leaves the AI, judged against whoever stands on its target tile (a zero one here is a leak)
	if (AIModule::zeroEffectMode() >= 1 && action.weapon
		&& (action.type == BA_HIT || action.type == BA_SNAPSHOT || action.type == BA_AUTOSHOT || action.type == BA_AIMEDSHOT))
	{
		Tile *tt = save->getTile(action.target);
		const BattleUnit *victim = tt ? tt->getOverlappingUnit(save) : nullptr;
		if (victim)
		{
			std::string terms;
			const int v = AIModule::zeroEffectVerdict(save, unit, action.type, action.weapon, victim, &terms);
			Log(LOG_INFO) << "[AITRACE] {\"ai2a\":\"exit\",\"rec\":" << rec << ",\"unit\":" << unit->getId() << ",\"side\":" << (int)unit->getFaction()
				<< ",\"target\":" << victim->getId() << ",\"t\":" << (int)action.type << ",\"v\":" << v << terms << "}";
		}
	}
	if (pending.trace)
	{
		std::ostringstream tiles;
		for (const auto &t : pending.traced)
		{
			tiles << (tiles.tellp() > 0 ? "," : "") << quoted(t.first) << ":" << jlist(t.second, false);
		}
		Log(LOG_INFO) << "[AITRACE] {\"v\":1,\"rec\":" << rec << ",\"unit\":" << unit->getId() << ",\"tiles\":{" << tiles.str() << "}}";
	}
	// the action runs now: follow it to its end
	exec = Exec();
	exec.rec = rec;
	exec.unit = unit->getId();
	exec.side = (int)save->getSide();
	exec.turn = save->getTurn();
	exec.tu = pending.tu;
	exec.units = std::move(pending.units);
	if (pending.krWatch)
	{
		exec.krWatch = true;
		std::ostringstream kr;
		kr << "kr.dec " << std::hex << pending.krDec;
		exec.trail.push_back(kr.str());
	}
	if (slot == 'p' && src && src->src == "patrol.node" && action.type == BA_WALK && param("OXCE_AI_RECORD_PATH", 0) > 0)
	{
		exec.patrol = true;
		exec.target = action.target;
		exec.bam = (int)action.getMoveType();
		for (const auto &m : set.moves)
		{
			if (m.tu >= 0 && m.tu <= pending.tu && m.tile != pending.pos) exec.reach.push_back({ m.tile, m.tu });
		}
		const auto &visible = *unit->getVisibleUnits();
		for (const auto *bu : *save->getUnits())
		{
			if (bu->isOut() || bu->getFaction() == unit->getFaction()) continue;
			const bool sees = std::find(visible.begin(), visible.end(), bu) != visible.end();
			exec.seen += sees ? 1 : 0;
			exec.known += sees || bu->getTurnsSinceSpottedByFaction(unit->getFaction()) <= unit->getIntelligence() ? 1 : 0;
		}
		std::set<int> lof, lofTu;
		for (const auto &c : set.acts)
		{
			if (c.kind != AiCandidates::ATTACK || c.lof != 1 || (c.type != BA_SNAPSHOT && c.type != BA_AUTOSHOT && c.type != BA_AIMEDSHOT)) continue;
			lof.insert(c.target);
			if (c.tu <= pending.tu) lofTu.insert(c.target);
		}
		exec.lof = (int)lof.size();
		exec.lofTu = (int)lofTu.size();
	}
	if (exposure(unit) && (action.type == BA_WALK || attackType(action.type)))
	{
		// EXPOSURE_END_TURN_V1: what the decision knew - the reach, the target, the hostile units it knew of ([AIEXPO] at the end)
		Expo &x = exec.expo;
		x.on = true;
		x.src = src ? src->src : std::string();
		x.type = (int)action.type;
		const bool walk = action.type == BA_WALK;
		const bool shotType = action.type == BA_SNAPSHOT || action.type == BA_AUTOSHOT || action.type == BA_AIMEDSHOT;
		auto starts = [&](const char *p) { return x.src.compare(0, std::string(p).size(), p) == 0; };
		x.cls = !walk ? (action.type == BA_HIT ? 'H' : shotType ? 'S' : 'X')
			: starts("firepoint") ? 'F' : starts("melee") ? 'M' : starts("patrol") ? 'P' : starts("ambush") ? 'A' : starts("escape") ? 'E' : 'O';
		x.goal = action.target;
		x.pos0 = pending.pos;
		x.tu0 = pending.tu;
		const Tile *tt = save->getTile(action.target);
		const BattleUnit *tgt = !walk ? (tt ? tt->getUnit() : nullptr)
			: (x.cls == 'F' || x.cls == 'M') && unit->getAIModule() ? unit->getAIModule()->getTarget() : nullptr;
		x.tgt = tgt ? tgt->getId() : -1;
		if (!walk)
		{
			x.cost = action.Time;
		}
		else if (x.cls == 'F' || x.cls == 'M')
		{
			// the follow-up attack: the cheapest listed attack of that kind on the target, else on anyone (-1: none listed)
			int any = -1, on = -1;
			for (const auto &c : set.acts)
			{
				const bool fits = x.cls == 'M' ? c.type == BA_HIT : (c.type == BA_SNAPSHOT || c.type == BA_AUTOSHOT || c.type == BA_AIMEDSHOT);
				if (c.kind != AiCandidates::ATTACK || !fits || c.tu < 0)
					continue;
				any = any < 0 ? c.tu : std::min(any, c.tu);
				if (c.target == x.tgt)
					on = on < 0 ? c.tu : std::min(on, c.tu);
			}
			x.cost = on >= 0 ? on : any;
		}
		x.haveTu = !pending.wantReach;
		for (const auto &m : set.moves)
		{
			if (m.kind == AiCandidates::MOVE && m.tu >= 0)
				x.moves.push_back({ m.tile, m.tu });
		}
		const auto &visible = *unit->getVisibleUnits();
		for (auto *bu : *save->getUnits())
		{
			if (bu->isOut() || bu->getFaction() != FACTION_HOSTILE)
				continue;
			const bool sees = std::find(visible.begin(), visible.end(), bu) != visible.end();
			const int since = bu->getTurnsSinceSpottedByFaction(unit->getFaction());
			if (sees || since <= unit->getIntelligence())
			{
				x.known.push_back(bu->getId());
				x.now += since == 0 ? 1 : 0;
			}
		}
	}
	pending.unit = -1;
}

}

void logDecision(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action)
{
	if (!active())
	{
		return;
	}
	uint64_t hashUnits, hashItems, hashOrder, hashMap, hashRng;
	stateHash(save, hashUnits, hashItems, hashOrder, hashMap, hashRng);
	// the order of the deciding unit's own inventory: the AI takes the first fitting item it finds
	StateHash own;
	for (const auto *it : *unit->getInventory())
	{
		own.add((long long)itemHash(it, unit->getId()));
	}
	const int side = save->getSide();
	if (side >= 0 && side < 3 && action.type != BA_NONE)
	{
		const bool attack = action.type == BA_AUTOSHOT || action.type == BA_SNAPSHOT || action.type == BA_AIMEDSHOT
			|| action.type == BA_HIT || action.type == BA_THROW || action.type == BA_LAUNCH
			|| action.type == BA_MINDCONTROL || action.type == BA_PANIC;
		++decided[side][attack ? 1 : 0];
	}
	const AIModule *ai = unit->getAIModule();
	BattleUnit *target = unit->getAIModule() ? unit->getAIModule()->getTarget() : nullptr;
	// the other side's units this side has laid eyes on during this turn: a decision may differ legitimately after that
	std::ostringstream seen;
	for (const auto *bu : *save->getUnits())
	{
		if (bu->getFaction() != unit->getFaction() && !bu->isOut() && bu->getTurnsSinceSpottedByFaction(unit->getFaction()) == 0)
		{
			seen << (seen.tellp() > 0 ? "," : "") << bu->getId();
		}
	}
	Log(LOG_INFO) << "[AIDECIDE] turn=" << save->getTurn()
		<< " side=" << (int)save->getSide()
		<< " unit=" << unit->getId()
		<< " n=" << action.number
		<< " from=" << unit->getPosition()
		<< " tu=" << unit->getTimeUnits()
		<< " mode=" << (ai ? ai->getAIMode() : -1)
		<< " act=" << (int)action.type
		<< " to=" << action.target
		<< " run=" << (action.run ? 1 : 0)
		<< " kneel=" << (action.kneel ? 1 : 0)
		<< " aim=" << (target ? target->getId() : -1)
		<< " weapon=" << (action.weapon ? action.weapon->getRules()->getType() : std::string("-"))
		<< " seen=" << (seen.tellp() > 0 ? seen.str() : std::string("-"))
		<< " hu=" << std::hex << hashUnits << " hi=" << hashItems << " ho=" << hashOrder << " hou=" << own.h << " hm=" << hashMap << " hr=" << hashRng
		<< " hr0=" << rngBefore << " ha0=" << aiBefore << " ha=" << (ai ? ai->probeHash() : 0) << std::dec;
	fairDecision(save, unit, action);
	if (record())
	{
		reachFallback(save, unit);
		writeRecord(save, unit, action, hashUnits, hashItems, hashOrder, hashMap, hashRng);
	}
	pathClose(unit);
}

void logCasualty(SavedBattleGame *save, const BattleUnit *victim, const BattleUnit *killer, const std::string &weapon,
	bool dead, int hitSide, bool terrain)
{
	if (!active())
	{
		return;
	}
	// how many of the other side had eyes on the victim, and how far the killer stood: in the open, flanked, sniped
	const UnitFaction other = victim->getOriginalFaction() == FACTION_HOSTILE ? FACTION_PLAYER : FACTION_HOSTILE;
	int seenBy = 0;
	for (auto *bu : *save->getUnits())
	{
		if (bu->getFaction() == other && !bu->isOut())
		{
			const auto *vis = bu->getVisibleUnits();
			seenBy += std::find(vis->begin(), vis->end(), victim) != vis->end() ? 1 : 0;
		}
	}
	int dist = -1;
	if (killer)
	{
		const Position d = killer->getPosition() - victim->getPosition();
		dist = (int)(std::sqrt((double)(d.x * d.x + d.y * d.y)) + 0.5);
	}
	static const char *sides[] = { "front", "left", "right", "rear", "under" };
	Log(LOG_INFO) << "[AICASUALTY] turn=" << save->getTurn()
		<< " side=" << (int)save->getSide()
		<< " victim=" << victim->getId()
		<< " vfaction=" << (int)victim->getOriginalFaction()
		<< " type=" << victim->getType()
		<< " how=" << (dead ? "dead" : "stun")
		<< " pos=" << victim->getPosition()
		<< " tu=" << victim->getTimeUnits()
		<< " kneel=" << (victim->isKneeled() ? 1 : 0)
		<< " seenby=" << seenBy
		<< " killer=" << (killer ? killer->getId() : -1)
		<< " kfaction=" << (killer ? (int)killer->getFaction() : -1)
		<< " ktype=" << (killer ? killer->getType() : std::string("-"))
		<< " dist=" << dist
		<< " weapon=" << weapon
		<< " hit=" << (hitSide >= 0 && hitSide < 5 ? sides[hitSide] : "-")
		<< " terrain=" << (terrain ? 1 : 0);
}

void event(SavedBattleGame *save, const char *what, const BattleUnit *unit, const Position &pos)
{
	if (!active())
	{
		return;
	}
	Log(LOG_INFO) << "[AIEVENT] turn=" << save->getTurn()
		<< " side=" << (int)save->getSide()
		<< " what=" << what
		<< " unit=" << (unit ? unit->getId() : -1)
		<< " pos=" << pos;
}

namespace
{

/// Where each side last laid eyes on each enemy, and how far that enemy has been seen to go in a turn (docs/AI_TRAINING.md):
/// the fair threat map knows the map, the sighting and an estimate of speed - never the enemy's position now or its TUs.
struct Sighting { Position pos; int turn; };
std::map<int, Sighting> lastSeen[3];
std::map<int, double> seenReach;
const double REACH_PRIOR = 8.0; // tiles a turn before anything is observed: an average walker

bool lastSeenAt(int faction, const Position &pos)
{
	for (const auto &s : lastSeen[faction])
	{
		if (s.second.pos == pos)
			return true;
	}
	return false;
}

void updateSightings(SavedBattleGame *save)
{
	for (const auto *e : *save->getUnits())
	{
		if (e->isOut())
		{
			continue;
		}
		for (int f = 0; f < 3; ++f)
		{
			if (f == (int)e->getFaction() || e->getTurnsSinceSpottedByFaction((UnitFaction)f) != 0)
			{
				continue;
			}
			auto it = lastSeen[f].find(e->getId());
			if (it != lastSeen[f].end() && save->getTurn() > it->second.turn)
			{
				const Position d = e->getPosition() - it->second.pos;
				const double moved = std::sqrt((double)(d.x * d.x + d.y * d.y)) / (save->getTurn() - it->second.turn);
				double &reach = seenReach[e->getId()];
				reach = std::max(reach, moved); // the estimate only grows
			}
			lastSeen[f][e->getId()] = { e->getPosition(), save->getTurn() };
		}
	}
}

/// Expected number of enemies the unit's side knows of that could have a line of fire on it after their next move:
/// each is somewhere within reach x (turns since seen + 1) of its sighting; 16 fixed points of that disc (no RNG - the battle
/// must not change), the engine's own line of fire from eye height to the unit. Also how many could be within 3 tiles (melee).
void threatOf(SavedBattleGame *save, BattleUnit *unit, double &threat, int &reachable)
{
	threat = 0;
	reachable = 0;
	Tile *tile = unit->getTile();
	if (!tile)
	{
		return;
	}
	static const double ring[16][2] = { {0, 0},
		{0.5, 0}, {-0.25, 0.43}, {-0.25, -0.43}, {0.25, 0.43}, {0.25, -0.43},
		{1, 0}, {0.81, 0.59}, {0.31, 0.95}, {-0.31, 0.95}, {-0.81, 0.59}, {-1, 0}, {-0.81, -0.59}, {-0.31, -0.95}, {0.31, -0.95}, {0.81, -0.59} };
	const Position at = unit->getPosition();
	std::map<int, const BattleUnit *> byId;
	for (const auto *u : *save->getUnits())
	{
		byId[u->getId()] = u;
	}
	for (const auto &s : lastSeen[(int)unit->getFaction()])
	{
		auto e = byId.find(s.first);
		if (e == byId.end() || e->second->isOut())
		{
			continue;
		}
		auto r = seenReach.find(s.first);
		const double radius = std::max(REACH_PRIOR, r != seenReach.end() ? r->second : 0.0) * (save->getTurn() - s.second.turn + 1);
		const Position d = at - s.second.pos;
		const double dist = std::sqrt((double)(d.x * d.x + d.y * d.y));
		reachable += dist <= radius + 3 ? 1 : 0;
		if (dist > radius + 30)
		{
			continue; // too far to shoot from anywhere it can be
		}
		int hits = 0, tried = 0;
		for (const auto &p : ring)
		{
			const Position q(s.second.pos.x + (int)std::lround(p[0] * radius), s.second.pos.y + (int)std::lround(p[1] * radius), s.second.pos.z);
			if (!save->getTile(q))
			{
				continue;
			}
			++tried;
			Position origin = q.toVoxel() + Position(8, 8, 20), scan;
			hits += save->getTileEngine()->canTargetUnit(&origin, tile, &scan, nullptr, false) ? 1 : 0;
		}
		threat += tried ? (double)hits / tried : 0.0;
	}
}

/// OXCE_AI_ATTRIB_PROBE: energy, burning turns, smoke and fire on the unit's tile; empty without the flag.
std::string attribState(const BattleUnit *unit)
{
	if (!attrib())
	{
		return std::string();
	}
	const Tile *tile = unit->getTile();
	std::ostringstream out;
	out << " en=" << unit->getEnergy() << "/" << unit->getBaseStats()->stamina << " burn=" << unit->getFire()
		<< " smoke=" << (tile ? tile->getSmoke() : -1) << " fire=" << (tile ? tile->getFire() : -1)
		<< " mana=" << unit->getMana() << "/" << unit->getBaseStats()->mana; // stun recovery of most armors counts it
	return out.str();
}

/// What the unit holds and carries: each hand as type:1 (loaded or needs no ammo) / type:0 (empty),
/// weapons with ammo outside the hands (it could draw them), ammo that fits a hand weapon (it could reload).
std::string handsOf(const BattleUnit *unit)
{
	std::ostringstream out;
	const BattleItem *hands[2] = { unit->getRightHandWeapon(), unit->getLeftHandWeapon() };
	const char *names[2] = { "rh", "lh" };
	for (int i = 0; i < 2; ++i)
	{
		out << " " << names[i] << "=";
		if (hands[i])
		{
			out << hands[i]->getRules()->getType() << ":" << (hands[i]->haveAnyAmmo() ? 1 : 0);
		}
		else
		{
			out << "-";
		}
	}
	int spare = 0, ammo = 0;
	for (const auto *bi : *unit->getInventory())
	{
		if (bi == hands[0] || bi == hands[1])
		{
			continue;
		}
		const RuleItem *rule = bi->getRules();
		if ((rule->getBattleType() == BT_FIREARM || rule->getBattleType() == BT_MELEE) && bi->haveAnyAmmo())
		{
			++spare;
		}
		for (const auto *h : hands)
		{
			if (h && h->isWeaponWithAmmo() && h->getRules()->getSlotForAmmo(rule) != -1)
			{
				++ammo;
				break;
			}
		}
	}
	out << " spare=" << spare << " ammo=" << ammo;
	return out.str();
}

}

bool escapeAlt(const BattleUnit *unit)
{
	static const bool on = envOn("OXCE_AI_ESCAPE_ALT_PROBE");
	return on && record() && careful(unit);
}

void escapeAltWrite(SavedBattleGame *save, BattleUnit *unit, const std::vector<int> &reachable, const Position &chosen, int score,
	int escapeTUs, bool run, const std::function<int(const Position &)> &spotting)
{
	HypoTag hypoTag("alt");
	const Position at = unit->getPosition();
	// the cost of each tile: the think's own findReachable, as the record took it (the same ask setupEscape's reachable comes from)
	const bool haveTu = pending.unit == unit->getId() && !pending.wantReach;
	std::map<int, int> tuOf;
	if (haveTu)
	{
		for (const auto &m : pending.set.moves)
		{
			if (m.kind == AiCandidates::MOVE && m.tu >= 0)
			{
				tuOf[save->getTileIndex(m.tile)] = m.tu;
			}
		}
	}
	tuOf[save->getTileIndex(at)] = 0;
	auto tuAt = [&](const Position &p) { auto it = tuOf.find(save->getTileIndex(p)); return it != tuOf.end() ? it->second : -1; };
	const int tuChosen = tuAt(chosen) >= 0 ? tuAt(chosen) : escapeTUs;
	const int cap = (int)param("OXCE_AI_ESCAPE_ALT_CAP", 8);

	// the side's knowledge: a copy of its sightings with the enemies it sees now put where they stand (updateSightings would
	// change what the other rules of the bot read later - the probe must not), the speed estimate read as it is
	const int f = (int)unit->getFaction();
	std::map<int, const BattleUnit *> byId;
	std::vector<BattleUnit *> now;
	std::map<int, Sighting> seen = lastSeen[f];
	for (auto *e : *save->getUnits())
	{
		byId[e->getId()] = e;
		if (!e->isOut() && e->getFaction() == FACTION_HOSTILE && e->getTurnsSinceSpottedByFaction((UnitFaction)f) == 0)
		{
			now.push_back(e);
			seen[e->getId()] = { e->getPosition(), save->getTurn() };
		}
	}
	struct Mem { Position pos; double radius; bool now; };
	std::vector<Mem> mem;
	for (const auto &s : seen)
	{
		auto e = byId.find(s.first);
		if (e == byId.end() || e->second->isOut() || e->second->getFaction() != FACTION_HOSTILE)
		{
			continue;
		}
		auto r = seenReach.find(s.first);
		const double radius = std::max(REACH_PRIOR, r != seenReach.end() ? r->second : 0.0) * (save->getTurn() - s.second.turn + 1);
		mem.push_back({ s.second.pos, radius, e->second->getTurnsSinceSpottedByFaction((UnitFaction)f) == 0 });
	}
	static const double ring[16][2] = { {0, 0},
		{0.5, 0}, {-0.25, 0.43}, {-0.25, -0.43}, {0.25, 0.43}, {0.25, -0.43},
		{1, 0}, {0.81, 0.59}, {0.31, 0.95}, {-0.31, 0.95}, {-0.81, 0.59}, {-1, 0}, {-0.81, -0.59}, {-0.31, -0.95}, {0.31, -0.95}, {0.81, -0.59} };

	// pass 1, every listed tile: the cheap features (line of fire from the seen and the remembered, reach, nearest, flags)
	struct Row { Position p; int tu, shoot, remembered, reach, near10, flags; long thr; int spot; };
	std::vector<Row> rows;
	auto one = [&](const Position &p, int tu)
	{
		Tile *tile = save->getTile(p);
		if (!tile)
		{
			return;
		}
		// a tile the unit does not stand on is checked as if it stood there, as getSpottingUnits does
		BattleUnit *potential = p == at ? nullptr : unit;
		int shoot = 0, remembered = 0, reach = 0;
		for (auto *e : now)
		{
			if (Position::distance2d(p, e->getPosition()) > 20)
			{
				continue;
			}
			Position origin = save->getTileEngine()->getSightOriginVoxel(e), scan;
			origin.z -= 2;
			shoot += save->getTileEngine()->canTargetUnit(&origin, tile, &scan, e, false, potential) ? 1 : 0;
		}
		double nearest = 1e9;
		for (const auto &m : mem)
		{
			const Position d = p - m.pos;
			const double dist = std::sqrt((double)(d.x * d.x + d.y * d.y));
			nearest = std::min(nearest, dist);
			reach += dist <= m.radius + 3 ? 1 : 0;
			if (!m.now && dist <= 20)
			{
				Position origin = m.pos.toVoxel() + Position(8, 8, 20), scan;
				remembered += save->getTileEngine()->canTargetUnit(&origin, tile, &scan, nullptr, false, potential) ? 1 : 0;
			}
		}
		const int flags = (tile->getFire() ? 1 : 0) | (tile->getDangerous() ? 2 : 0) | (tile->getSmoke() ? 4 : 0);
		rows.push_back({ p, tu, shoot, remembered, reach, mem.empty() ? -1 : (int)std::lround(nearest * 10), flags, -1, -1 });
	};
	// the threat after the enemies' move (16 points of each remembered one's reach ring) - the dear part
	auto threatAt = [&](const Position &p) -> long
	{
		Tile *tile = save->getTile(p);
		BattleUnit *potential = p == at ? nullptr : unit;
		double threat = 0;
		for (const auto &m : mem)
		{
			const Position d = p - m.pos;
			if (std::sqrt((double)(d.x * d.x + d.y * d.y)) > m.radius + 30)
			{
				continue;
			}
			int hits = 0, tried = 0;
			for (const auto &q0 : ring)
			{
				const Position q(m.pos.x + (int)std::lround(q0[0] * m.radius), m.pos.y + (int)std::lround(q0[1] * m.radius), m.pos.z);
				if (!save->getTile(q))
				{
					continue;
				}
				++tried;
				Position origin = q.toVoxel() + Position(8, 8, 20), scan;
				hits += save->getTileEngine()->canTargetUnit(&origin, tile, &scan, nullptr, false, potential) ? 1 : 0;
			}
			threat += tried ? (double)hits / tried : 0.0;
		}
		return std::lround(threat * 100);
	};
	one(at, 0);
	bool chosenIn = chosen == at;
	for (int index : reachable)
	{
		const Position p = save->getTileCoords(index);
		if (p == at)
		{
			continue;
		}
		const int tu = tuAt(p);
		chosenIn = chosenIn || p == chosen;
		if (p == chosen || (tu >= 0 && tu <= tuChosen + cap))
		{
			one(p, tu);
		}
	}
	if (!chosenIn)
	{
		one(chosen, tuAt(chosen));
	}
	// pass 2: threat and the oracle only for the chosen tile and the tiles that could still dominate it - no worse on shoot,
	// reach and nearest, no fire or danger the chosen has not, better in anything of shoot, remembered, reach, nearest
	// (dominance wants two strict gains and threat gives one at most); the rest are written with -1
	const Row *ch = nullptr;
	for (const auto &r : rows)
	{
		if (r.p == chosen)
		{
			ch = &r;
		}
	}
	auto nearOf = [](int n) { return n < 0 ? INT_MAX : n; };
	int dear = 0;
	for (auto &r : rows)
	{
		bool full = &r == ch;
		if (!full && ch)
		{
			full = r.shoot <= ch->shoot && r.reach <= ch->reach && nearOf(r.near10) >= nearOf(ch->near10) && !(r.flags & 3 & ~ch->flags)
				&& (r.shoot < ch->shoot || r.remembered < ch->remembered || r.reach < ch->reach || nearOf(r.near10) > nearOf(ch->near10));
		}
		if (full)
		{
			r.thr = threatAt(r.p);
			r.spot = spotting(r.p);
			++dear;
		}
	}
	std::ostringstream tiles;
	int written = 0;
	for (const auto &r : rows)
	{
		tiles << (written++ ? "," : "") << "[" << r.p.x << "," << r.p.y << "," << r.p.z << "," << r.tu << "," << r.spot << "," << r.shoot
			<< "," << r.remembered << "," << r.thr << "," << r.reach << "," << r.near10 << "," << r.flags << "]";
	}
	Log(LOG_INFO) << "[AIESCALT] {\"v\":2,\"unit\":" << unit->getId() << ",\"rec\":" << recordNo << ",\"turn\":" << save->getTurn()
		<< ",\"at\":[" << at.x << "," << at.y << "," << at.z << "],\"chosen\":[" << chosen.x << "," << chosen.y << "," << chosen.z
		<< "],\"score\":" << score << ",\"etu\":" << escapeTUs << ",\"run\":" << (run ? 1 : 0) << ",\"tuc\":" << tuChosen
		<< ",\"cap\":" << cap << ",\"havetu\":" << (haveTu ? 1 : 0) << ",\"inreach\":" << (chosenIn ? 1 : 0)
		<< ",\"n\":" << reachable.size() << ",\"now\":" << now.size() << ",\"mem\":" << mem.size() << ",\"m\":" << written
		<< ",\"dear\":" << dear << ",\"tiles\":[" << tiles.str() << "]}";
}

bool watchPoint(SavedBattleGame *save, const BattleUnit *unit, Position &out)
{
	static const bool on = envOn("OXCE_AI_WATCH");
	if (!on || !careful(unit))
	{
		return false;
	}
	updateSightings(save); // what the side sees now joins what it saw before; nothing it has not seen
	std::map<int, const BattleUnit *> byId;
	for (const auto *u : *save->getUnits())
	{
		byId[u->getId()] = u;
	}
	// the enemy nearest to reaching the unit: its distance from its sighting less how far it can have gone since
	double best = 1e9;
	bool found = false;
	for (const auto &s : lastSeen[(int)unit->getFaction()])
	{
		auto e = byId.find(s.first);
		if (e == byId.end() || e->second->isOut() || s.second.pos == unit->getPosition())
		{
			continue;
		}
		auto r = seenReach.find(s.first);
		const double radius = std::max(REACH_PRIOR, r != seenReach.end() ? r->second : 0.0) * (save->getTurn() - s.second.turn + 1);
		const Position d = unit->getPosition() - s.second.pos;
		const double margin = std::sqrt((double)(d.x * d.x + d.y * d.y)) - radius;
		if (margin < best)
		{
			best = margin;
			out = s.second.pos;
			found = true;
		}
	}
	return found;
}

bool halfWalk(SavedBattleGame *save, const BattleUnit *unit)
{
	static const bool on = envOn("OXCE_AI_HALF");
	if (!on || !careful(unit))
	{
		return false;
	}
	// "in contact" is the side's own memory of a living enemy: the engine's known-enemies count is kept for the alien side only
	updateSightings(save);
	std::map<int, const BattleUnit *> byId;
	for (const auto *u : *save->getUnits())
	{
		byId[u->getId()] = u;
	}
	for (const auto &s : lastSeen[(int)unit->getFaction()])
	{
		auto e = byId.find(s.first);
		if (e != byId.end() && !e->second->isOut())
		{
			return true;
		}
	}
	return false;
}

int closeEnemies(SavedBattleGame *save, const BattleUnit *unit, const Position &pos)
{
	static const bool on = envOn("OXCE_AI_GAP");
	if (!on || !careful(unit))
	{
		return 0;
	}
	// only what the side sees now: 28 % of the bot's turns ended within 2 tiles of a visible enemy, half its melee losses
	const UnitFaction own = unit->getFaction();
	int close = 0;
	for (const auto *e : *save->getUnits())
	{
		if (e->isOut() || e->getFaction() == own || e->getFaction() == FACTION_NEUTRAL
			|| e->getTurnsSinceSpottedByFaction(own) != 0 || e->getPosition().z != pos.z)
		{
			continue;
		}
		close += Position::distance2d(pos, e->getPosition()) <= 2 ? 1 : 0;
	}
	return close;
}

bool revive(SavedBattleGame *save, BattleUnit *unit, BattleAction *action, const std::vector<int> &reachable)
{
	static const bool on = envOn("OXCE_AI_REVIVE");
	if (!on || !careful(unit))
	{
		return false;
	}
	// 18.6 % of the bot's dead were lying unconscious and got finished off, and half of them one stimulant would have raised
	BattleItem *kit = nullptr;
	for (auto *item : *unit->getInventory())
	{
		const RuleItem *rule = item->getRules();
		if (rule->getBattleType() == BT_MEDIKIT && (rule->getMediKitType() == BMT_STIMULANT || rule->getMediKitType() == BMT_NORMAL)
			&& rule->getStunRecovery() > 0 && item->getStimulantQuantity() > 0
			&& rule->getAllowTargetGround() && rule->getAllowTargetFriendGround())
		{
			kit = item;
			break;
		}
	}
	if (!kit)
	{
		return false;
	}
	BattleActionCost use(BA_USE, unit, kit);
	const int useTU = use.Time + 4; // the AI's hardcoded 4 TUs for picking the kit up, as its own self-use pays
	// the same bodies the player's medikit takes: small, woundable, lying where they fell (ActionMenuState)
	auto downed = [&](BattleUnit *bu)
	{
		if (bu->getStatus() != STATUS_UNCONSCIOUS || bu->getOriginalFaction() != unit->getOriginalFaction() || bu->isBigUnit()
			|| bu->getHealth() <= 0 || (!bu->isWoundable() && !kit->getRules()->getAllowTargetImmune()))
		{
			return false;
		}
		const Tile *tile = save->getTile(bu->getPosition());
		if (!tile)
		{
			return false;
		}
		for (const auto *bi : *const_cast<Tile *>(tile)->getInventory())
		{
			if (bi->getUnit() == bu)
			{
				return true;
			}
		}
		return false;
	};
	for (auto *bu : *save->getUnits())
	{
		if (bu->getPosition() != unit->getPosition() || bu == unit || !downed(bu))
		{
			continue;
		}
		// OXCE_AI_REVIVE=2: dose on until the stun is below half the health - raised with stun just under it and no time units,
		// the comrade fell again and was killed standing (0.033 -> 0.059 a battle on r17s5..s7)
		static const bool dose = getenv("OXCE_AI_REVIVE") && atoi(getenv("OXCE_AI_REVIVE")) >= 2;
		while (kit->getStimulantQuantity() > 0 && (bu->getStatus() == STATUS_UNCONSCIOUS
			|| (dose && !bu->isOut() && bu->getStunlevel() * 2 >= bu->getHealth())))
		{
			const bool wasDown = bu->getStatus() == STATUS_UNCONSCIOUS;
			BattleAction stim;
			stim.weapon = kit;
			stim.type = BA_USE;
			stim.actor = unit;
			stim.updateTU();
			stim.Time += 4;
			if (!stim.spendTU())
			{
				tally(unit, "revive.short");
				break;
			}
			save->getTileEngine()->medikitUse(&stim, bu, BMA_STIMULANT, BODYPART_TORSO);
			tally(unit, !wasDown ? "revive.dose" : bu->getStatus() == STATUS_UNCONSCIOUS ? "revive.use" : "revive.up");
			save->getTileEngine()->medikitRemoveIfEmpty(&stim);
		}
		return false;
	}
	// no body here: walk onto the nearest one this turn's time units reach with one use to spare
	Position best;
	int bestTU = -1;
	for (auto *bu : *save->getUnits())
	{
		if (bu == unit || !downed(bu) || std::find(reachable.begin(), reachable.end(), save->getTileIndex(bu->getPosition())) == reachable.end())
		{
			continue;
		}
		const int walk = save->getPathfinding()->reachedTU(bu->getPosition());
		if (walk < 0 || walk + useTU > unit->getTimeUnits() || (bestTU >= 0 && walk >= bestTU))
		{
			continue;
		}
		bestTU = walk;
		best = bu->getPosition();
	}
	if (bestTU < 0)
	{
		return false;
	}
	tally(unit, "revive.walk");
	action->type = BA_WALK;
	action->target = best;
	action->run = false;
	return true;
}

int turretsSeeing(SavedBattleGame *save, BattleUnit *unit, const Position &pos)
{
	static const bool on = envOn("OXCE_AI_TURRET");
	if (!on || !careful(unit))
	{
		return 0;
	}
	HypoTag hypoTag("turret");
	// 12 % of the base's dead: the NINJA_RAID_SITE chaingun turret, median 15 tiles away - the engine's spotter count stops at 20
	Tile *tile = save->getTile(pos);
	if (!tile)
	{
		return 0;
	}
	updateSightings(save);
	const UnitFaction own = unit->getFaction();
	int seeing = 0;
	for (auto *e : *save->getUnits())
	{
		if (e->isOut() || e->getFaction() == own || e->getFaction() == FACTION_NEUTRAL || e->getArmor()->allowsMoving())
		{
			continue;
		}
		if (!e->getArmor()->isAlwaysVisible() && lastSeen[(int)own].find(e->getId()) == lastSeen[(int)own].end())
		{
			continue; // the side has never seen it
		}
		Position origin = save->getTileEngine()->getSightOriginVoxel(e);
		origin.z -= 2;
		Position scan;
		if (save->getTileEngine()->canTargetUnit(&origin, tile, &scan, e, false, pos != unit->getPosition() ? unit : nullptr))
		{
			++seeing;
		}
	}
	return seeing;
}

bool flee(SavedBattleGame *save, BattleUnit *unit, BattleAction *action, const std::vector<int> &reachable)
{
	static const bool on = envOn("OXCE_AI_FLEE");
	if (!on || !careful(unit))
	{
		return false;
	}
	HypoTag hypoTag("flee");
	// 5 % of the base's turns: the soldier sees an enemy, stays put and spends under a quarter of its time units - killed
	// in the enemy's turn 2.7 % (empty hands 6.6 %, health under half 36 %), 15 % of the losses in the enemy's turn;
	// the cover rules need a tile fewer see than now, and next to the enemy there is none
	// no weapon the unit can use - empty hands are not enough: armour's empty-hand weapon (STR_GAUNTLET_CLAW) is the bot's
	// top killer, 11 % of its kills, and fleeing with it cost 9.5 % of the kills and 4.9 % of the wins (f20s5, f20s9)
	const bool unarmed = !unit->getMainHandWeapon() && !unit->getUtilityWeapon(BT_MELEE);
	const bool hurt = unit->getHealth() * 2 < unit->getBaseStats()->health || unit->getStunlevel() * 2 >= unit->getHealth();
	if ((!unarmed && !hurt) || unit->getTimeUnits() * 4 < unit->getBaseStats()->tu)
	{
		return false;
	}
	const UnitFaction own = unit->getFaction();
	std::vector<BattleUnit *> seen;
	for (auto *e : *save->getUnits())
	{
		if (!e->isOut() && e->getFaction() != own && e->getFaction() != FACTION_NEUTRAL && e->getTurnsSinceSpottedByFaction(own) == 0
			&& Position::distance2d(e->getPosition(), unit->getPosition()) <= 25)
		{
			seen.push_back(e);
		}
	}
	if (seen.empty())
	{
		return false;
	}
	TileEngine *te = save->getTileEngine();
	// fewer lines of fire first, then distance to the nearest (up to 20 tiles), then the time units the walk takes
	auto score = [&](const Position &pos, int walk, int &lines)
	{
		Tile *tile = save->getTile(pos);
		int nearest = 20;
		lines = 0;
		for (auto *e : seen)
		{
			nearest = std::min(nearest, Position::distance2d(pos, e->getPosition()));
			Position origin = te->getSightOriginVoxel(e);
			origin.z -= 2;
			Position scan;
			if (te->canTargetUnit(&origin, tile, &scan, e, false, pos != unit->getPosition() ? unit : nullptr))
			{
				++lines;
			}
		}
		return -1000 * lines + 10 * nearest - walk / 10;
	};
	int hereLines = 0, bestLines = 0, lines = 0;
	int best = score(unit->getPosition(), 0, hereLines);
	bestLines = hereLines;
	Position bestPos = unit->getPosition();
	for (int index : reachable)
	{
		Position pos = save->getTileCoords(index);
		const int walk = save->getPathfinding()->reachedTU(pos);
		if (walk <= 0 || pos == unit->getPosition())
		{
			continue;
		}
		const int s = score(pos, walk, lines);
		if (s > best)
		{
			best = s;
			bestPos = pos;
			bestLines = lines;
		}
	}
	if (bestPos == unit->getPosition())
	{
		tally(unit, unarmed ? "flee.stay.unarmed" : "flee.stay.hurt");
		return false;
	}
	// out: to a tile fewer of them can shoot at; back: the same lines of fire, only farther
	tally(unit, bestLines < hereLines ? (unarmed ? "flee.out.unarmed" : "flee.out.hurt") : (unarmed ? "flee.back.unarmed" : "flee.back.hurt"));
	action->type = BA_WALK;
	action->target = bestPos;
	action->run = false; // the reachable tiles and their time units are the walking ones
	return true;
}

int maxActions(const BattleUnit *unit)
{
	// the engine moves to the next unit after 2 actions: a clawed soldier next to the enemy hits twice for 9 TU each and stands
	// with 260 of 282 left (d9probe, 127 such hits on 22 battles) - a player hits on until the enemy falls
	static const int n = getenv("OXCE_AI_ACTIONS") ? atoi(getenv("OXCE_AI_ACTIONS")) : 0;
	return n > 2 && careful(unit) ? n : 2;
}

bool patrolOutOfEnergy(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action, bool pushed)
{
	static const bool on = active() && envOn("OXCE_AI_ENERGY_PATROL_END");
	if (!on || !pushed)
	{
		return false;
	}
	// the same count as [AIPATROL] v3: stop energy, a static neighbour step exists, and it costs more energy than is left
	const BattleActionMove bam = action.getMoveType();
	if (firstStep(save, unit, bam, true).stop != "energy")
	{
		return false;
	}
	int snEn, snN;
	staticStep(save, unit, bam, snEn, snN);
	return snN > 0 && unit->getEnergy() < snEn;
}

namespace
{
/// The energy at the start of the unit's next turn and the armor's stun recovery then, if it had `energy` now: the turn
/// first gives the energy back (BattleUnit::prepareNewTurn -> updateUnitStats(true, false) -> prepareEnergy), then
/// prepareStun reads the armor's recovery at that energy (updateUnitStats(false, true)). The rest of the unit as it is now.
/// The energy is set for the formulas and put back: a negative spendEnergy adds.
void stunRecoveryAt(BattleUnit *unit, int energy, int &energyNext, int &stunRecovery)
{
	const int was = unit->getEnergy();
	unit->spendEnergy(was - energy);
	Soldier *soldier = unit->getGeoscapeSoldier();
	int bonus = 0;
	if (soldier)
	{
		for (const auto *b : *soldier->getBonuses(nullptr))
		{
			bonus += b->getEnergyRecovery(unit);
		}
	}
	int recovery = unit->getArmor()->getEnergyRecovery(unit, bonus);
	recovery -= (energy * (unit->getFatalWound(BODYPART_TORSO) * 10)) / 100;
	energyNext = Clamp(energy + recovery, 0, (int)unit->getBaseStats()->stamina);
	unit->spendEnergy(energy - energyNext);
	bonus = 0;
	if (soldier)
	{
		for (const auto *b : *soldier->getBonuses(nullptr))
		{
			bonus += b->getStunRegeneration(unit);
		}
	}
	stunRecovery = unit->getArmor()->getStunRegeneration(unit, bonus);
	unit->spendEnergy(energyNext - was);
}
}

bool patrolStunReserve(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action, bool pushed)
{
	static const bool v1 = active() && envOn("OXCE_AI_PATROL_STUN_RESERVE");
	static const bool v2 = active() && envOn("OXCE_AI_PATROL_STUN_PREFIX");
	if (!(v1 || v2) || !pushed || !careful(unit))
	{
		return false;
	}
	// the steps UnitWalkBState will pay for: each one while the time units and the energy left cover it
	Pathfinding *pf = save->getPathfinding();
	const std::vector<int> &path = pf->getPath();
	const size_t requested = path.size();
	int tu = 0, energy = 0, steps = 0;
	std::vector<PathfindingCost> spent; // what the walk has spent after each of those steps
	Position p = unit->getPosition();
	for (auto it = path.rbegin(); it != path.rend(); ++it) // paths are stored in reverse order
	{
		PathfindingStep r = pf->getTUCost(p, *it, unit, nullptr, action.getMoveType());
		if (r.cost.time == Pathfinding::INVALID_MOVE_COST || tu + r.cost.time > unit->getTimeUnits()
			|| energy + r.cost.energy > unit->getEnergy())
		{
			break;
		}
		tu += r.cost.time;
		energy += r.cost.energy;
		++steps;
		spent.push_back(PathfindingCost(tu, energy));
		p = r.pos;
	}
	const int now = unit->getEnergy(), stamina = (int)unit->getBaseStats()->stamina;
	int restNext, rest, afterNext, after, fullNext, full;
	stunRecoveryAt(unit, now, restNext, rest);
	stunRecoveryAt(unit, now - energy, afterNext, after);
	stunRecoveryAt(unit, stamina, fullNext, full);
	const bool block = energy > 0 && after <= 0 && after < full;
	// V2: the longest prefix of these steps after which the same check passes; 0 steps - stay and recover
	int keep = steps, keepSt = after;
	if (v2 && block)
	{
		keep = 0;
		keepSt = rest;
		for (int k = steps - 1; k >= 1; --k)
		{
			const int e = spent[k - 1].energy;
			int n, st;
			stunRecoveryAt(unit, now - e, n, st);
			if (!(e > 0 && st <= 0 && st < full))
			{
				keep = k;
				keepSt = st;
				break;
			}
		}
	}
	const PathfindingCost keepCost = keep > 0 ? spent[keep - 1] : PathfindingCost();
	tally(unit, !block ? (after <= 0 && energy > 0 ? "patrol.stunres.flat" : "patrol.stunres.pass")
		: !v2 ? "patrol.stunres.block" : keep > 0 ? "patrol.stunres.cut" : "patrol.stunres.stay");
	Log(LOG_INFO) << "[AISTUNRES] {\"v\":" << (v2 ? 2 : 1) << ",\"unit\":" << unit->getId() << ",\"turn\":" << save->getTurn()
		<< ",\"block\":" << (block ? 1 : 0) << ",\"en\":" << now << ",\"maxen\":" << stamina << ",\"tu\":" << unit->getTimeUnits()
		<< ",\"path\":" << requested << ",\"steps\":" << steps << ",\"step_tu\":" << tu << ",\"step_en\":" << energy
		<< ",\"en_next_rest\":" << restNext << ",\"st_rest\":" << rest << ",\"en_next_after\":" << afterNext << ",\"st_after\":" << after
		<< ",\"st_full\":" << full << ",\"keep\":" << (v2 ? keep : block ? 0 : steps) << ",\"keep_tu\":" << keepCost.time
		<< ",\"keep_en\":" << keepCost.energy << ",\"st_keep\":" << keepSt
		<< ",\"stun\":" << unit->getStunlevel() << ",\"hp\":" << unit->getHealth()
		<< ",\"mana\":" << unit->getMana() << ",\"armor\":\"" << unit->getArmor()->getType() << "\"}";
	if (block)
	{
		std::ostringstream s;
		s << "stunres e" << now << "-" << energy << " st" << rest << ">" << after;
		if (v2)
		{
			s << " keep" << keep << "/" << steps;
		}
		addTrail(unit, s.str().c_str());
	}
	if (v2 && block && keep > 0)
	{
		pf->keepPathPrefix(keep, keepCost);
	}
	return block && (!v2 || keep == 0);
}

int firepointPathOver(SavedBattleGame *save, const BattleUnit *unit, int tuMax, int energyMax, Pathfinding *pf)
{
	static const bool on = active() && envOn("OXCE_AI_FIREPOINT_ENERGY_PATH");
	if (!on)
	{
		return 0;
	}
	// the path is the one calculate(unit, pos, BAM_NORMAL) found - often bresenhamPath, which does not look at energy at all;
	// its steps are costed the way findReachable costs them (penalty in the TU, none in the energy); pf - CELL_PROF's own
	if (!pf)
	{
		pf = save->getPathfinding();
	}
	const std::vector<int> &path = pf->getPath();
	int tu = 0, energy = 0;
	Position p = unit->getPosition();
	for (auto it = path.rbegin(); it != path.rend(); ++it) // paths are stored in reverse order
	{
		PathfindingStep r = pf->getTUCost(p, *it, unit, nullptr, BAM_NORMAL);
		tu += r.cost.time + r.penalty.time;
		energy += r.cost.energy;
		p = r.pos;
	}
	return (energy > energyMax ? 1 : 0) | (tu > tuMax ? 2 : 0);
}

void firepointDropped(const BattleUnit *unit, int droppedByEnergy, int overByTu)
{
	if (droppedByEnergy)
	{
		++tallies[std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "firepoint.energy"];
	}
	std::ostringstream s;
	s << "firepoint.energy n" << droppedByEnergy << " t" << overByTu << " mt" << (int)unit->getMovementType() << " en" << unit->getEnergy();
	addTrail(unit, s.str().c_str());
}

void firepointBlocked(BattleUnit *unit, const BattleAction &action, int dir)
{
	static const bool on = active() && envOn("OXCE_AI_FIREPOINT_BLOCKED");
	if (on && unit->getAIModule())
	{
		unit->getAIModule()->firepointWalkBlocked(action, dir);
	}
}

unsigned long long knownRevision(SavedBattleGame *save, const BattleUnit *unit)
{
	StateHash h;
	for (const auto *bu : *save->getUnits())
	{
		// a unit the side does not see is not in it: neither where it stands nor whether it is out
		if (bu->getFaction() != unit->getFaction() && bu->getTurnsSinceSpottedByFaction(unit->getFaction()) != 0)
		{
			continue;
		}
		h.add(bu->getId());
		h.add(bu->getPosition().x); h.add(bu->getPosition().y); h.add(bu->getPosition().z);
		h.add((int)bu->getStatus()); h.add(bu->isOut() ? 1 : 0);
	}
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *tile = save->getTile(i);
		for (int part = O_FLOOR; part < O_MAX; ++part)
		{
			int id = -1, set = -1;
			tile->getMapData(&id, &set, (TilePart)part);
			h.add(id * 256 + set);
			h.add(tile->isUfoDoorOpen((TilePart)part) ? 1 : 0);
		}
		h.add(tile->getFire()); h.add(tile->getSmoke());
	}
	return h.h;
}

bool firepointBlockedSalt()
{
	static const bool on = active() && envOn("OXCE_AI_FIREPOINT_BLOCKED_SALT");
	return on;
}

bool firepointTargetCell()
{
	static const bool on = active() && envOn("OXCE_AI_FIREPOINT_TARGET_CELL");
	return on;
}

void firepointTargetCellRejected(const BattleUnit *unit, const Position &cell, bool found, const Position &point)
{
	const std::string side = unit->getFaction() == FACTION_PLAYER ? "p." : "h.";
	++tallies[side + "firepoint.target_cell_rejected"];
	++tallies[side + (found ? "firepoint.target_cell_rejected_then_found_other" : "firepoint.target_cell_rejected_then_no_firepoint")];
	std::ostringstream s;
	s << "firepoint.target_cell " << cell.x << "," << cell.y << "," << cell.z << " -> ";
	if (found) s << point.x << "," << point.y << "," << point.z;
	else s << "none";
	addTrail(unit, s.str().c_str());
}

bool knownOccupantPath()
{
	// UPSTREAM_SPOT blocks every unit the side spotted this turn, the target included: one mechanism, not two
	static const bool on = active() && envOn("OXCE_AI_KNOWN_OCCUPANT_PATH") && !upstreamSpot();
	return on;
}

void knownOccupantDecided(const BattleUnit *unit, const BattleUnit *occupant, int age, int hits, const BattleUnit *aggro, const char *walk)
{
	if (unit->getFaction() != FACTION_HOSTILE)
	{
		return;
	}
	if (occupant)
	{
		++tallies["h.knownocc.target_set"];
	}
	else if (age > 0)
	{
		++tallies["h.knownocc.target_age_old"];
	}
	if (!occupant || hits == 0)
	{
		return;
	}
	++tallies["h.knownocc.blocked"];
	++tallies[std::string("h.knownocc.blocked_") + walk];
	++tallies[aggro == occupant ? "h.knownocc.target_is_aggro" : "h.knownocc.target_not_aggro"];
	const Position p = occupant->getPosition();
	std::ostringstream s;
	s << "knownocc " << occupant->getId() << " " << p.x << "," << p.y << "," << p.z << " b" << hits;
	addTrail(unit, s.str().c_str());
}

void knownOccupantWalked(const BattleUnit *unit, const BattleUnit *occupant, int hits, const Position &to, bool found)
{
	if (!occupant || hits == 0)
	{
		return;
	}
	++tallies[found ? "h.knownocc.path_replanned" : "h.knownocc.no_path"];
	std::ostringstream s;
	s << "knownocc.walk b" << hits << " " << to.x << "," << to.y << "," << to.z << " " << (found ? "found" : "none");
	addTrail(unit, s.str().c_str());
}

bool knownOccupantPathV2()
{
	static const bool on = active() && envOn("OXCE_AI_KNOWN_OCCUPANT_PATH_V2") && !knownOccupantPath() && !upstreamSpot();
	return on;
}

void knownOccupantV2Decided(const BattleUnit *unit, const char *branch, const BattleUnit *target, bool old, int hits, bool chosen)
{
	const std::string b = std::string("h.knownocc2.") + branch;
	if (old)
	{
		++tallies[b + ".target_age_old"];
	}
	if (!target)
	{
		return;
	}
	++tallies[b + ".target_set"];
	if (hits == 0)
	{
		return;
	}
	++tallies[b + ".search_blocked"];
	if (chosen)
	{
		++tallies[b + ".search_blocked_chosen"];
	}
	const Position p = target->getPosition();
	std::ostringstream s;
	s << "knownocc2 " << branch << " " << target->getId() << " " << p.x << "," << p.y << "," << p.z << " b" << hits;
	addTrail(unit, s.str().c_str());
}

void knownOccupantV2Walked(const BattleUnit *unit, const char *branch, int hits, const Position &to, bool found)
{
	const std::string b = std::string("h.knownocc2.walk_") + branch;
	++tallies[b];
	if (hits == 0)
	{
		return;
	}
	++tallies[b + (found ? ".path_replanned" : ".no_path")];
	std::ostringstream s;
	s << "knownocc2.walk " << branch << " b" << hits << " " << to.x << "," << to.y << "," << to.z << " " << (found ? "found" : "none");
	addTrail(unit, s.str().c_str());
}

bool patrolReuseProbe()
{
	static const bool on = active() && envOn("OXCE_AI_PATROL_REUSE_PROBE");
	return on;
}

void patrolReuseDecided(const BattleUnit *unit, const char *cls, const char *route, bool chosen, const std::string &trail)
{
	const std::string b = std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "patrol.reuse.";
	++tallies[b + cls];
	if (route)
	{
		++tallies[b + "route_" + route];
	}
	if (chosen)
	{
		++tallies[b + "chosen." + cls];
	}
	addTrail(unit, trail.c_str());
}

bool patrolNoPathProbe()
{
	static const bool on = patrolReuseProbe() && envOn("OXCE_AI_PATROL_NOPATH_PROBE");
	return on;
}

bool stalePatrolNode()
{
	static const bool on = active() && envOn("OXCE_AI_STALE_PATROL_NODE");
	return on;
}

void stalePatrolChecked(const BattleUnit *unit, bool cleared, const Position &old, int age, const Position &now)
{
	const std::string b = std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "patrol_stale.";
	++tallies[b + "checked"];
	if (!cleared)
	{
		return;
	}
	++tallies[b + "no_path"];
	++tallies[b + "cleared"];
	++tallies[b + (now.x != -1 ? "reselected" : "reselect_failed")];
	std::ostringstream s;
	s << "patrol.stale old " << old.x << "," << old.y << "," << old.z << " age " << age << " new ";
	if (now.x != -1)
	{
		s << now.x << "," << now.y << "," << now.z;
	}
	else
	{
		s << "-";
	}
	addTrail(unit, s.str().c_str());
}

bool staleShadow()
{
	static const bool on = stalePatrolNode() && envOn("OXCE_AI_STALE_SHADOW");
	return on;
}

void staleShadowAsk(SavedBattleGame *save, BattleUnit *unit, const Position &node, bool noPath, int expanded, int cost, long long ns)
{
	// the real search: b straight path, a A* found, f A* found none, r refused before searching
	const char real = expanded > 0 ? (noPath ? 'f' : 'a') : (noPath ? 'r' : 'b');
	std::ostringstream s;
	s << "[AIPF] stale unit=" << unit->getId() << " side=" << (unit->getFaction() == FACTION_PLAYER ? "p" : "h")
		<< " from=" << unit->getPosition().x << "," << unit->getPosition().y << "," << unit->getPosition().z
		<< " to=" << node.x << "," << node.y << "," << node.z << " d=" << (int)Position::distance(unit->getPosition(), node)
		<< " real=" << real << " exp=" << expanded << " cost=" << (noPath ? -1 : cost) << " ns=" << ns;
	static const int weights[] = { 1, 2, 4, 1000 };
	for (int w : weights)
	{
		int wexp = 0, wcost = -1;
		const auto t0 = std::chrono::steady_clock::now();
		const int ans = save->getPathfinding()->witnessReach(unit, node, w, wexp, wcost);
		const long long wns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
		s << " w" << w << "=" << ans << "/" << wexp << "/" << wcost << "/" << wns;
	}
	Log(LOG_INFO) << s.str();
}

int staleExact()
{
	static const int mode = [] { const int m = stalePatrolNode() ? (int)param("OXCE_AI_STALE_EXACT", 0) : 0; return m >= 0 && m <= 3 ? m : 0; }();
	return mode;
}

void staleExactAsked(const BattleUnit *unit, const Position &node, int ans, int expanded, int full)
{
	const std::string b = std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "stale_witness_";
	++tallies[b + (ans == 1 ? "yes" : ans == 0 ? "no" : "unknown")];
	tallies[b + "expanded"] += expanded;
	if (ans != 1 && ans != 0)
	{
		++tallies[b + "fallback_full"];
		return;
	}
	if (full < 0)
	{
		return;
	}
	++tallies[b + "verified"];
	if (full != ans)
	{
		++tallies[b + "mismatch"];
		Log(LOG_INFO) << "[AIPF] stale_exact mismatch unit=" << unit->getId() << " from=" << unit->getPosition().x << ","
			<< unit->getPosition().y << "," << unit->getPosition().z << " to=" << node.x << "," << node.y << "," << node.z
			<< " witness=" << ans << " full=" << full;
	}
}

void patrolNoPathDecided(const BattleUnit *unit, const char *cause, bool chosen)
{
	const std::string b = std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "patrol.nopath.";
	++tallies[b + cause];
	if (chosen)
	{
		++tallies[b + "chosen." + cause];
	}
}

namespace
{

bool blockedStepOn()
{
	static const bool on = active() && envOn("OXCE_AI_BLOCKED_STEP");
	return on;
}

int unitTurnOf(const SavedBattleGame *save)
{
	return save->getTurn() * 8 + (int)save->getSide();
}

BlockedStepCount &blockedCountOf(const BattleUnit *unit)
{
	const int f = (int)unit->getFaction();
	return blockedCount[f >= 0 && f < 3 ? f : 2];
}

/// one count to the battle's [AIBLOCKSTEP] line and to the tac column of [AIRESULT] (p./h.blockstep.<name>): the second
/// is what the stations' ai_probe.py keeps; no trail entry, the callers note the detail themselves
void blockedBump(const BattleUnit *unit, int BlockedStepCount::*field, const std::string &name)
{
	++(blockedCountOf(unit).*field);
	++tallies[std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "blockstep." + name];
}

std::string dirList(const std::vector<int> &dirs)
{
	std::string s;
	for (int d : dirs) s += (s.empty() ? "d" : ",d") + std::to_string(d);
	return s;
}

void blockedStepReport()
{
	if (!active())
	{
		return;
	}
	// the flag's own line, also off: the proof of which artefact played (R-087)
	std::ostringstream s;
	s << "[AIBLOCKSTEP] mode=" << (blockedStepOn() ? 1 : 0);
	static const char *const sides[3] = { "player", "hostile", "neutral" };
	for (int i = 0; i < 3; ++i)
	{
		const BlockedStepCount &c = blockedCount[i];
		s << " " << sides[i] << ".recorded=" << c.recorded << " " << sides[i] << ".suppressed=" << c.suppressed
			<< " " << sides[i] << ".rerouted=" << c.rerouted << " " << sides[i] << ".no_path=" << c.noPath
			<< " " << sides[i] << ".invalidated_revision=" << c.invRevision << " " << sides[i] << ".invalidated_turn=" << c.invTurn;
		std::string by;
		for (const auto &b : c.bySource) by += (by.empty() ? "" : ",") + b.first + ":" + std::to_string(b.second);
		s << " " << sides[i] << ".by_source=" << (by.empty() ? "-" : by);
	}
	// the unit-turns that had steps suppressed, by how many different steps
	int distinct[4] = {};
	for (const auto &t : blockedPerTurn) ++distinct[std::min<size_t>(t.second.size(), 3)];
	s << " distinct_per_unit_turn=1:" << distinct[1] << ",2:" << distinct[2] << ",3+:" << distinct[3];
	Log(LOG_INFO) << s.str();
}

}

void blockedStepStop(SavedBattleGame *save, BattleUnit *unit, int dir)
{
	if (!blockedStepOn() || !unit->getAIModule())
	{
		return;
	}
	const int turn = unitTurnOf(save);
	const unsigned long long kr = knownRevision(save, unit);
	BlockedSteps &m = blockedSteps[unit->getId()];
	if (m.turn == turn && m.from == unit->getPosition() && m.kr == kr)
	{
		if (std::find(m.dirs.begin(), m.dirs.end(), dir) == m.dirs.end()) m.dirs.push_back(dir);
	}
	else
	{
		if (m.turn != -1 && m.turn != turn) blockedBump(unit, &BlockedStepCount::invTurn, "inv.turn");
		else if (m.turn != -1) blockedBump(unit, &BlockedStepCount::invRevision, "inv.rev");
		m.turn = turn;
		m.from = unit->getPosition();
		m.kr = kr;
		m.dirs.assign(1, dir);
	}
	blockedBump(unit, &BlockedStepCount::recorded, "recorded");
	note(unit, ("blockstep.recorded" + dirList(m.dirs)).c_str());
}

void blockedStepDecide(SavedBattleGame *save, BattleUnit *unit)
{
	if (!blockedStepOn())
	{
		return;
	}
	const auto it = blockedSteps.find(unit->getId());
	if (it == blockedSteps.end())
	{
		return;
	}
	const BlockedSteps &m = it->second;
	const char *why = nullptr;
	if (m.turn != unitTurnOf(save))
	{
		why = "turn";
		blockedBump(unit, &BlockedStepCount::invTurn, "inv.turn");
	}
	else if (m.from != unit->getPosition() || knownRevision(save, unit) != m.kr)
	{
		// the unit's own position is in the revision: moving off the tile changes it
		why = "revision";
		blockedBump(unit, &BlockedStepCount::invRevision, "inv.rev");
	}
	if (why)
	{
		note(unit, (std::string("blockstep.invalidated.") + why + " " + dirList(m.dirs)).c_str());
		blockedSteps.erase(it);
	}
}

void blockedStepPlan(SavedBattleGame *save, BattleUnit *unit, const BattleAction &action)
{
	if (!blockedStepOn())
	{
		return;
	}
	const auto it = blockedSteps.find(unit->getId());
	if (it == blockedSteps.end())
	{
		return;
	}
	// blockedStepDecide checked this decision's turn, tile and revision; nothing moved since
	Pathfinding *pf = save->getPathfinding();
	const int first = pf->getStartDirection();
	const std::vector<int> &dirs = it->second.dirs;
	if (first == -1 || std::find(dirs.begin(), dirs.end(), first) == dirs.end())
	{
		return;
	}
	blockedBump(unit, &BlockedStepCount::suppressed, "suppressed");
	const auto src = decisionSource.find(unit->getId());
	std::string source = src != decisionSource.end() && !src->second.empty() ? src->second : std::string("?");
	// both lists are name:count,name:count
	for (char &ch : source) if (ch == ' ' || ch == ',' || ch == ':' || ch == '=') ch = '_';
	++blockedCountOf(unit).bySource[source];
	++tallies[std::string(unit->getFaction() == FACTION_PLAYER ? "p." : "h.") + "blockstep.src." + source];
	std::vector<int> &perTurn = blockedPerTurn[{ unit->getId(), it->second.turn }];
	if (std::find(perTurn.begin(), perTurn.end(), first) == perTurn.end()) perTurn.push_back(first);
	pf->setBannedFirst(dirs);
	pf->calculate(action.actor, action.target, BAM_NORMAL);
	pf->setBannedFirst({});
	const int now = pf->getStartDirection();
	if (now == -1)
	{
		blockedBump(unit, &BlockedStepCount::noPath, "no_path");
		// the walk the old code took here was stopped at once and counted an abort; the unit decides the same again with
		// nothing changed, and only the abort cap (AIModule::think, 200) ends that - without it the turn never ends
		unit->increaseAIWalkAbortCounter();
	}
	else blockedBump(unit, &BlockedStepCount::rerouted, "rerouted");
	note(unit, ("blockstep.suppressed d" + std::to_string(first) + " -> " + (now == -1 ? std::string("none") : "d" + std::to_string(now))).c_str());
	// FIREPOINT_BLOCKED_V2_INTEROP: no way round the remembered step, and blockedStepDecide kept the memory at this revision -
	// the FP record gets the stop on that step the old walk would have made (the AI module checks it is the firepoint walk)
	static const bool interop = envOn("OXCE_AI_FIREPOINT_BLOCKED") && envOn("OXCE_AI_FIREPOINT_BLOCKED_V1_INTEROP");
	if (now == -1 && interop && unit->getAIModule())
	{
		unit->getAIModule()->firepointStepSuppressed(action, first);
	}
}

void logState(SavedBattleGame *save, const char *when)
{
	if (!active())
	{
		return;
	}
	updateSightings(save);
	for (auto *bu : *save->getUnits())
	{
		if (bu->getStatus() == STATUS_DEAD || bu->getStatus() == STATUS_IGNORE_ME)
		{
			continue;
		}
		std::ostringstream sees;
		for (const auto *v : *bu->getVisibleUnits())
		{
			sees << (sees.tellp() > 0 ? "," : "") << v->getId();
		}
		// what the tile is worth (docs/AI_TRAINING.md, [AITILE] data): how many of the other side have eyes on the unit
		// right now (truth), how many of them its own side knows this turn and the nearest known one, how dark it stands
		const UnitFaction own = bu->getFaction();
		int seenBy = 0, known = 0, near = -1;
		for (auto *e : *save->getUnits())
		{
			if (e->isOut() || e->getFaction() == own || e->getFaction() == FACTION_NEUTRAL)
			{
				continue;
			}
			const auto *vis = e->getVisibleUnits();
			seenBy += std::find(vis->begin(), vis->end(), bu) != vis->end() ? 1 : 0;
			if (e->getTurnsSinceSpottedByFaction(own) == 0)
			{
				++known;
				const Position d = e->getPosition() - bu->getPosition();
				const int dist = (int)(std::sqrt((double)(d.x * d.x + d.y * d.y)) + 0.5);
				near = near < 0 ? dist : std::min(near, dist);
			}
		}
		const Tile *tile = bu->getTile();
		// the threat map only for the side whose turn just ended: its outcome comes with the next snapshot
		const bool ended = (std::string(when) == "aistart" && own == FACTION_PLAYER)
			|| ((std::string(when) == "pstart" || std::string(when) == "before") && own == FACTION_HOSTILE);
		double threat = -1;
		int reachable = -1;
		if (ended && !bu->isOut())
		{
			threatOf(save, bu, threat, reachable);
		}
		Log(LOG_INFO) << "[AISTATE] " << when
			<< " turn=" << save->getTurn()
			<< " unit=" << bu->getId()
			<< " type=" << bu->getType()
			<< " faction=" << (int)bu->getFaction()
			<< " status=" << (int)bu->getStatus()
			<< " pos=" << bu->getPosition()
			<< " dir=" << bu->getDirection()
			<< " tu=" << bu->getTimeUnits()
			<< " hp=" << bu->getHealth() << "/" << bu->getBaseStats()->health
			<< " stun=" << bu->getStunlevel()
			<< " morale=" << bu->getMorale()
			<< " kneel=" << (bu->isKneeled() ? 1 : 0)
			<< " weapon=" << (bu->getMainHandWeapon() ? bu->getMainHandWeapon()->getRules()->getType() : std::string("-"))
			<< " spotted=" << bu->getTurnsSinceSpottedByFaction(FACTION_HOSTILE)
			<< " sniped=" << bu->getTurnsLeftSpottedForSnipersByFaction(FACTION_HOSTILE)
			<< " sees=" << (sees.tellp() > 0 ? sees.str() : std::string("-"))
			<< " seenby=" << seenBy
			<< " known=" << known
			<< " near=" << near
			<< " shade=" << (tile ? tile->getShade() : -1)
			<< " tumax=" << bu->getBaseStats()->tu
			<< " wounds=" << bu->getFatalWounds()
			<< " threat=" << threat
			<< " reach=" << reachable
			<< handsOf(bu)
			<< attribState(bu);
	}
}

namespace
{
struct MedikitSnap { int unit = -1, hp = 0, stun = 0, fatal = 0, energy = 0, tu = 0, morale = 0; };
MedikitSnap medikitSnap;

bool medikitOn()
{
	static const bool on = envOn("OXCE_AI_MEDIPROBE");
	return on && record();
}
}

void medikitBefore(const BattleUnit *unit, int)
{
	if (!medikitOn())
	{
		return;
	}
	medikitSnap = { unit->getId(), unit->getHealth(), unit->getStunlevel(), unit->getFatalWounds(), unit->getEnergy(),
		unit->getTimeUnits(), unit->getMorale() };
}

void medikitAfter(const BattleUnit *unit, int kind, int used)
{
	const SavedBattleGame *save = thinkSave;
	if (!medikitOn() || !save || medikitSnap.unit != unit->getId())
	{
		return;
	}
	const MedikitSnap &s = medikitSnap;
	const int health = unit->getBaseStats()->health, stamina = unit->getBaseStats()->stamina;
	const bool heal = kind == BMT_HEAL;
	// AIModule::medikit_think step 2, on the state before the loop
	const int pctHealth = health > 0 ? Clamp((s.hp - s.stun) * 100 / health, 0, 100) : 0;
	const int pctEnergy = stamina > 0 ? Clamp(s.energy * 100 / stamina, 0, 100) : 0;
	const bool urgent = s.stun + s.fatal >= s.hp;
	int chance = 0, chanceEnergy = 0;
	if (heal && s.fatal > 0)
	{
		chance = urgent ? 100 : 120 - pctHealth * 4;
		chance = urgent ? 100 : chance <= 0 ? 5 : std::min(chance, 100);
	}
	else if (!heal)
	{
		chance = s.stun > 0 ? (urgent ? 100 : Clamp(140 - pctHealth * 7, 0, 100)) : 0;
		chanceEnergy = pctEnergy < 40 ? Clamp(120 - pctEnergy * 3, 0, 100) : 0;
	}
	// step 3: what the unit carries and what it may use on itself now
	int present = 0, typeOk = 0, self = 0, usable = 0, charged = 0, affordable = 0;
	for (BattleItem *bi : *unit->getInventory())
	{
		const RuleItem *r = bi->getRules();
		if (r->getBattleType() != BT_MEDIKIT)
		{
			continue;
		}
		++present;
		if (r->getMediKitType() != kind && r->getMediKitType() != BMT_NORMAL)
		{
			continue;
		}
		++typeOk;
		if (!r->getAllowTargetSelf())
		{
			continue;
		}
		++self;
		if (save->getTurn() < r->getAIUseDelay(save->getMod()))
		{
			continue;
		}
		++usable;
		// step 5: a charge for the wish and the time units for it (the action's cost plus the hardcoded 4)
		const bool charge = heal ? bi->getHealQuantity() > 0
			: bi->getStimulantQuantity() > 0 && ((s.stun > 0 && r->getStunRecovery() > 0) || (pctEnergy < 40 && r->getEnergyRecovery() > 0));
		if (!charge)
		{
			continue;
		}
		++charged;
		BattleAction a;
		a.weapon = bi;
		a.type = BA_USE;
		a.actor = const_cast<BattleUnit *>(unit);
		a.updateTU();
		a.Time += 4;
		affordable += a.haveTU();
	}
	const char *why = "used";
	if (used <= 0)
	{
		why = health <= 0 || stamina <= 0 ? "sanity"
			: (heal ? s.fatal <= 0 : s.stun <= 0 && pctEnergy >= 40) ? "no_need"
			: !present ? "no_medikit"
			: !typeOk ? "wrong_type"
			: !self ? "no_self"
			: !usable ? "delay"
			: !charged ? "no_charge"
			: !affordable ? "no_tu"
			: "dice_no";
	}
	Log(LOG_INFO) << "[AIMEDI] {\"v\":1,\"unit\":" << unit->getId() << ",\"turn\":" << save->getTurn() << ",\"side\":" << (int)unit->getFaction()
		<< ",\"bot\":" << (careful(unit) ? 1 : 0) << ",\"kind\":\"" << (heal ? "heal" : "stim") << "\",\"hp\":" << s.hp << ",\"maxhp\":" << health
		<< ",\"stun\":" << s.stun << ",\"fatal\":" << s.fatal << ",\"en\":" << s.energy << ",\"maxen\":" << stamina << ",\"tu\":" << s.tu
		<< ",\"mor\":" << s.morale << ",\"present\":" << present << ",\"typeok\":" << typeOk << ",\"self\":" << self << ",\"usable\":" << usable
		<< ",\"charged\":" << charged << ",\"afford\":" << affordable << ",\"urgent\":" << (urgent ? 1 : 0) << ",\"chance\":" << chance
		<< ",\"chance_en\":" << chanceEnergy << ",\"used\":" << used << ",\"why\":\"" << why << "\",\"hp1\":" << unit->getHealth()
		<< ",\"stun1\":" << unit->getStunlevel() << ",\"fatal1\":" << unit->getFatalWounds() << ",\"tu1\":" << unit->getTimeUnits() << "}";
	medikitSnap.unit = -1;
}

namespace
{

/// AI2-B2: the explosion TileEngine::explode is applying now, the ray tile it is on, and its hits so far
struct Blast
{
	bool on = false;
	int id = -1, hits = 0, owner = -1, ownerFaction = -1;
	int rayPower = 0;
	double l = 0;
	Position center;
	std::string head;
};
Blast blast;
int blastNo = 0;
/// what each recorded decision aimed at, and the throw that put each grenade where it lies (a delayed explosion)
/// a waypoint launch (wayPointAction): the target unit, its tile (explosiveEfficacy's targetPos), the first and the last waypoint
struct Waypoints { bool on = false; int target = -1, targetFaction = -1, count = 0; Position tactical, first, last; };
struct Aim { int unit = -1, type = 0, turn = 0; Position to; std::string weapon; Waypoints wp; };
std::map<int, Aim> aimOf;
std::map<int, int> thrownBy;
/// wayPointAction's last pick per unit, until that unit's next recorded decision
std::map<int, Waypoints> waypointsOf;
/// explosiveEfficacy's terms since the last recorded decision
std::vector<EffNote> effNotes;

bool attackKind(int type)
{
	return type == BA_THROW || type == BA_LAUNCH || type == BA_AUTOSHOT || type == BA_SNAPSHOT || type == BA_AIMEDSHOT
		|| type == BA_HIT || type == BA_USE;
}

}

bool blastProbe()
{
	static const bool on = envOn("OXCE_AI_BLAST_PROBE");
	return on && record();
}

void blastBegin(SavedBattleGame *save, const BattleActionAttack &attack, const Position &center, int power, int powerUsed,
	const RuleDamageType *type, int radius)
{
	if (!blastProbe())
	{
		return;
	}
	const bool nested = blast.on;
	blast = Blast();
	blast.on = true;
	blast.id = blastNo++;
	blast.center = center.toTile();
	BattleItem *di = attack.damage_item;
	BattleUnit *owner = attack.attacker;
	// a grenade lying on the ground explodes with no attacker: the unit that threw it last
	if (!owner && di)
		owner = di->getPreviousOwner();
	blast.owner = owner ? owner->getId() : -1;
	blast.ownerFaction = owner ? (int)owner->getFaction() : -1;
	int rec = -1;
	const char *src = "none";
	auto thrown = di ? thrownBy.find(di->getId()) : thrownBy.end();
	if (thrown != thrownBy.end())
	{
		rec = thrown->second;
		src = "item";
	}
	const bool inExec = attack.attacker && exec.rec >= 0 && attack.attacker->getId() == exec.unit;
	if (rec < 0 && inExec)
	{
		rec = exec.rec;
		src = "exec";
	}
	else if (rec < 0 && attack.attacker)
	{
		src = "other";
	}
	std::ostringstream h;
	h << "[AIBLAST] {\"v\":1,\"b\":" << blast.id << ",\"turn\":" << save->getTurn() << ",\"side\":" << (int)save->getSide() << ",\"rec\":" << rec
		<< ",\"src\":\"" << src << "\",\"inexec\":" << (inExec ? 1 : 0) << ",\"exec_rec\":" << exec.rec
		<< ",\"att\":" << (attack.attacker ? attack.attacker->getId() : -1) << ",\"own\":" << blast.owner << ",\"of\":" << blast.ownerFaction
		<< ",\"oof\":" << (owner ? (int)owner->getOriginalFaction() : -1) << ",\"at\":" << (int)attack.type
		<< ",\"w\":" << quoted(attack.weapon_item ? attack.weapon_item->getRules()->getType() : std::string())
		<< ",\"di\":" << quoted(di ? di->getRules()->getType() : std::string()) << ",\"dbt\":" << (di ? (int)di->getRules()->getBattleType() : -1)
		<< ",\"dt\":" << (int)type->ResistType << ",\"pw\":" << power << ",\"pwu\":" << powerUsed << ",\"r\":" << radius
		<< ",\"rr\":" << type->RadiusReduction << ",\"c\":" << pos(blast.center) << ",\"cv\":" << pos(center) << ",\"nested\":" << (nested ? 1 : 0);
	auto aim = aimOf.find(rec);
	if (aim != aimOf.end())
	{
		h << ",\"aim\":" << pos(aim->second.to) << ",\"aim_t\":" << aim->second.type << ",\"aim_u\":" << aim->second.unit << ",\"aim_turn\":"
			<< aim->second.turn << ",\"aim_w\":" << quoted(aim->second.weapon);
		const Waypoints &wp = aim->second.wp;
		if (wp.on)
		{
			// a waypoint launch: aim is the first waypoint; the tactical target (the tile explosiveEfficacy weighed) apart
			h << ",\"wp\":1,\"tac\":" << pos(wp.tactical) << ",\"tac_u\":" << wp.target << ",\"tac_f\":" << wp.targetFaction
				<< ",\"wp0\":" << pos(wp.first) << ",\"wpn\":" << wp.count << ",\"wpz\":" << pos(wp.last);
		}
	}
	else
	{
		h << ",\"aim\":null";
	}
	blast.head = h.str();
}

void blastTile(int power, double l, int)
{
	if (blast.on)
	{
		blast.rayPower = power;
		blast.l = l;
	}
}

void blastEnd(SavedBattleGame *)
{
	if (!blast.on)
	{
		return;
	}
	Log(LOG_INFO) << blast.head << ",\"hits\":" << blast.hits << "}";
	blast = Blast();
}

bool blastBefore(const BattleUnit *unit, BlastPre &pre)
{
	if (!blast.on || !unit)
	{
		return false;
	}
	pre.hp = unit->getHealth();
	pre.stun = unit->getStunlevel();
	pre.fire = unit->getFire();
	pre.tu = unit->getTimeUnits();
	pre.morale = unit->getMorale();
	pre.status = (int)unit->getStatus();
	pre.down = isDown(unit);
	for (int s = 0; s < 5; ++s)
		pre.armor[s] = unit->getArmor((UnitSide)s);
	dmgNote = DmgNote();
	dmgNote.armed = true;
	return true;
}

void blastAfter(SavedBattleGame *, const BattleUnit *unit, const Position &relative, int damage, const BlastPre &pre)
{
	const DmgNote n = dmgNote;
	dmgNote = DmgNote();
	if (!blast.on || !unit)
	{
		return;
	}
	++blast.hits;
	const int hp = unit->getHealth(), stun = unit->getStunlevel();
	const bool dead = hp <= 0;
	const bool ko = !dead && stun >= hp;
	const char *rel = "other";
	if (unit->getId() == blast.owner)
		rel = "self";
	else if (blast.ownerFaction >= 0 && (int)unit->getFaction() == blast.ownerFaction)
		rel = "ally";
	else if ((blast.ownerFaction == FACTION_HOSTILE && unit->getFaction() == FACTION_PLAYER)
		|| (blast.ownerFaction == FACTION_PLAYER && unit->getFaction() == FACTION_HOSTILE))
		rel = "enemy";
	else if (unit->getFaction() == FACTION_NEUTRAL)
		rel = "civ";
	const Position up = unit->getPosition();
	const int side = n.reached ? n.side : -1;
	Log(LOG_INFO) << "[AIBHIT] {\"v\":1,\"b\":" << blast.id << ",\"u\":" << unit->getId() << ",\"ut\":" << quoted(unit->getType())
		<< ",\"f\":" << (int)unit->getFaction() << ",\"of\":" << (int)unit->getOriginalFaction() << ",\"rel\":\"" << rel << "\""
		<< ",\"st0\":" << pre.status << ",\"down0\":" << (pre.down ? 1 : 0) << ",\"pos\":" << pos(up)
		<< ",\"d2\":" << Position::distance2d(up, blast.center) << ",\"dz\":" << (up.z - blast.center.z) << ",\"l\":" << blast.l
		<< ",\"rp\":" << blast.rayPower << ",\"dmg\":" << damage << ",\"rv\":" << pos(relative)
		<< ",\"reached\":" << (n.reached ? 1 : 0) << ",\"side\":" << side << ",\"part\":" << (n.reached ? n.part : -1)
		<< ",\"res\":" << n.resisted << ",\"scr\":" << n.scripted << ",\"arm\":" << n.armor << ",\"aa\":" << n.afterArmor
		<< ",\"arm1\":" << (side >= 0 && side < 5 ? unit->getArmor((UnitSide)side) : -1)
		<< ",\"armall\":[" << pre.armor[0] << "," << pre.armor[1] << "," << pre.armor[2] << "," << pre.armor[3] << "," << pre.armor[4] << "]"
		<< ",\"mhp\":" << unit->getBaseStats()->health << ",\"hp\":[" << pre.hp << "," << hp << "],\"stun\":[" << pre.stun << "," << stun
		<< "],\"fire\":[" << pre.fire << "," << unit->getFire() << "],\"tu\":[" << pre.tu << "," << unit->getTimeUnits()
		<< "],\"mor\":[" << pre.morale << "," << unit->getMorale() << "],\"dead\":" << (dead ? 1 : 0) << ",\"ko\":" << (ko ? 1 : 0) << "}";
}

void effDone(const EffNote &note)
{
	if (blastProbe())
	{
		if (effNotes.size() >= 100000)
			effNotes.clear();
		effNotes.push_back(note);
	}
}

void blastDecision(SavedBattleGame *save, const BattleUnit *unit, const BattleAction &action, int rec)
{
	if (!blastProbe())
	{
		return;
	}
	const int type = (int)action.type;
	if (attackKind(type))
	{
		Aim &a = aimOf[rec];
		a.unit = unit->getId();
		a.type = type;
		a.turn = save->getTurn();
		a.to = action.target;
		a.weapon = action.weapon ? action.weapon->getRules()->getType() : std::string();
		a.wp = Waypoints();
		auto wp = waypointsOf.find(unit->getId());
		// matched by the waypoints alone: meleeAction (selectPointNearTarget) may move action.target to a tile next to the
		// target after wayPointAction and keep BA_LAUNCH, and the missile still flies by these waypoints (aim stays action.target)
		if (wp != waypointsOf.end() && action.type == BA_LAUNCH && !action.waypoints.empty() && action.waypoints.front() == wp->second.first
			&& action.waypoints.back() == wp->second.last && (int)action.waypoints.size() == wp->second.count)
		{
			a.wp = wp->second;
		}
		// the tile explosiveEfficacy weighed: the target's own tile for a waypoint launch, the action's target otherwise
		const Position weighed = a.wp.on ? a.wp.tactical : action.target;
		if (action.type == BA_THROW && action.weapon)
		{
			thrownBy[action.weapon->getId()] = rec;
		}
		// the terms of the calls for this unit and this target: one line per radius and grenade flag, the last call wins
		std::map<std::pair<int, int>, std::pair<const EffNote *, int>> last;
		for (const auto &e : effNotes)
		{
			if (e.unit == unit->getId() && e.x == weighed.x && e.y == weighed.y && e.z == weighed.z)
			{
				auto &slot = last[{ e.radius, e.grenade ? 1 : 0 }];
				slot.first = &e;
				++slot.second;
			}
		}
		for (const auto &l : last)
		{
			const EffNote &e = *l.second.first;
			std::ostringstream u;
			for (const auto &v : e.units)
			{
				u << (u.tellp() > 0 ? "," : "") << "[" << v[0] << "," << v[1] << "," << v[2] << "," << v[3] << "]";
			}
			Log(LOG_INFO) << "[AIEFF] {\"v\":1,\"rec\":" << rec << ",\"unit\":" << e.unit << ",\"t\":" << type << ",\"tpos\":[" << e.x << ","
				<< e.y << "," << e.z << "],\"r\":" << e.radius << ",\"g\":" << (e.grenade ? 1 : 0) << ",\"diff\":" << e.diff << ",\"desp\":"
				<< e.desp << ",\"hurt\":" << (e.hurt ? 1 : 0) << ",\"kami\":" << (e.kamikaze ? 1 : 0) << ",\"tf\":" << e.targetFaction
				<< ",\"u\":[" << u.str() << "],\"en\":" << e.enemies << ",\"eff\":" << e.efficacy << ",\"res\":" << e.result
				<< ",\"path\":\"" << e.path << "\",\"calls\":" << l.second.second << (a.wp.on ? ",\"wp\":1" : "")
				<< (e.noDiff ? ",\"nodiff\":1}" : "}");
		}
	}
	effNotes.clear();
	waypointsOf.erase(unit->getId());
}

void blastWaypoints(const BattleUnit *unit, const BattleUnit *target, const std::list<Position> &waypoints)
{
	if (!blastProbe() || !unit || !target || waypoints.empty())
	{
		return;
	}
	Waypoints &w = waypointsOf[unit->getId()];
	w.on = true;
	w.target = target->getId();
	w.targetFaction = (int)target->getFaction();
	w.count = (int)waypoints.size();
	w.tactical = target->getPosition();
	w.first = waypoints.front();
	w.last = waypoints.back();
}

int nextRec()
{
	return recordNo;
}

// AI2-G HYPO_LOS diagnostics (OXCE_AI_HYPO_LOS=1): see AiProbe.h. Nothing here is read by play.
namespace
{

/// One candidate tile of a caller's search, in the order the caller met it: canTargetUnit's hypothetical verdicts on it
/// without the fix (old) and with it (new), the escape's turret checks apart, the caller's score.
struct HypoEntry
{
	Position pos;
	int calls = 0, oldN = 0, newN = 0, unknown = 0, onTile = 0, naive = 0, tOld = 0, tNew = 0;
	bool scored = false;
	int score = 0, pre = INT_MIN, scaleD = 0, scaleP = 0;
	int ambOld = -1, ambNew = 0;
};
struct HypoCtx
{
	std::string ctx;
	const BattleUnit *unit = nullptr;
	int spotNow = 0, rec = 0;
	std::vector<HypoEntry> entries;
};
struct HypoSum
{
	long long calls = 0, flips = 0, toSeen = 0, onTile = 0, naive = 0, unknown = 0;
};
/// per context: begun, ended, contexts with a changed entry, entries, changed entries
struct HypoCtxSum
{
	long long begun = 0, ended = 0, changed = 0, entries = 0, entriesChanged = 0;
};
std::vector<HypoCtx> hypoStack;
const char *hypoTagNow = nullptr;
bool hypoOldNow = false;
std::map<std::string, HypoSum> hypoSums;
std::map<std::string, HypoCtxSum> hypoCtxSums;
std::set<std::pair<int, std::string>> hypoTagLogged;

HypoEntry &hypoEntryAt(HypoCtx &c, const Position &pos)
{
	if (c.entries.empty() || c.entries.back().pos != pos || c.entries.back().scored)
	{
		c.entries.emplace_back();
		c.entries.back().pos = pos;
	}
	return c.entries.back();
}

bool hypoChanged(const HypoEntry &e)
{
	return e.oldN != e.newN || e.tOld != e.tNew || (e.ambOld >= 0 && e.ambOld != e.ambNew);
}

void hypoScore(const char *what, const Position &pos, int score)
{
	if (!hypoLos() || hypoStack.empty() || hypoStack.back().ctx != what)
	{
		return;
	}
	HypoEntry &e = hypoEntryAt(hypoStack.back(), pos);
	e.scored = true;
	e.score = score;
}

void hypoAmbushAccepted()
{
	// the ambush node passed both checks with the fix (hypoAmbushNode opened its entry)
	if (hypoLos() && !hypoStack.empty() && hypoStack.back().ctx == "ambush" && !hypoStack.back().entries.empty())
	{
		hypoStack.back().entries.back().ambNew = 1;
	}
}

void hypoReport()
{
	if (!hypoLos())
	{
		return;
	}
	std::ostringstream s;
	s << "[AITRACE] {\"ai2g\":\"sum\",\"open\":" << hypoStack.size() << ",\"calls\":{";
	bool first = true;
	for (const auto &k : hypoSums)
	{
		s << (first ? "" : ",") << "\"" << k.first << "\":[" << k.second.calls << "," << k.second.flips << "," << k.second.toSeen << ","
			<< k.second.onTile << "," << k.second.naive << "," << k.second.unknown << "]";
		first = false;
	}
	s << "},\"ctx\":{";
	first = true;
	for (const auto &k : hypoCtxSums)
	{
		s << (first ? "" : ",") << "\"" << k.first << "\":[" << k.second.begun << "," << k.second.ended << "," << k.second.changed << ","
			<< k.second.entries << "," << k.second.entriesChanged << "]";
		first = false;
	}
	s << "}}";
	Log(LOG_INFO) << s.str();
}

}

int hypoLos()
{
	static const int on = param("OXCE_AI_HYPO_LOS", 0) == 1 ? 1 : 0;
	return on;
}

bool hypoForceOld()
{
	return hypoOldNow;
}

void hypoNote(const BattleUnit *potential, const BattleUnit *exclude, const Position &pos, bool oldSeen, bool newSeen, bool onTile,
	bool lineFree)
{
	if (!hypoLos())
	{
		return;
	}
	HypoCtx *c = hypoStack.empty() ? nullptr : &hypoStack.back();
	// the AI unit the check is made for, and the other unit - the one whose knowledge decides whether the AI may ask
	const BattleUnit *ai = c && c->unit ? c->unit : potential;
	const BattleUnit *other = potential == ai ? exclude : potential;
	const bool flip = oldSeen != newSeen;
	const bool unknown = flip && ai && other && other != ai
		&& other->getTurnsSinceSpottedByFaction(ai->getFaction()) > ai->getIntelligence();
	const bool naive = onTile && !oldSeen && lineFree;
	const std::string key = hypoTagNow ? std::string("tag:") + hypoTagNow : (c ? c->ctx : std::string("none"));
	HypoSum &sum = hypoSums[key];
	++sum.calls;
	sum.flips += flip ? 1 : 0;
	sum.toSeen += !oldSeen && newSeen ? 1 : 0;
	sum.onTile += onTile ? 1 : 0;
	sum.naive += naive ? 1 : 0;
	sum.unknown += unknown ? 1 : 0;
	if (hypoTagNow && !(c && c->ctx == "escape" && std::strcmp(hypoTagNow, "turret") == 0))
	{
		// the probe's own checks and the on-tile control: one line per record and tag that flipped, for the first divergence
		if (flip && hypoTagLogged.insert(std::make_pair(recordNo, std::string(hypoTagNow))).second)
		{
			Log(LOG_INFO) << "[AITRACE] {\"ai2g\":\"tag\",\"tag\":\"" << hypoTagNow << "\",\"rec\":" << recordNo
				<< ",\"unit\":" << (ai ? ai->getId() : -1) << ",\"at\":[" << pos.x << "," << pos.y << "," << pos.z << "]}";
		}
		return;
	}
	if (!c)
	{
		return;
	}
	HypoEntry &e = hypoEntryAt(*c, pos);
	if (hypoTagNow)
	{
		e.tOld += oldSeen ? 1 : 0;
		e.tNew += newSeen ? 1 : 0;
	}
	else
	{
		++e.calls;
		e.oldN += oldSeen ? 1 : 0;
		e.newN += newSeen ? 1 : 0;
	}
	e.unknown += unknown ? 1 : 0;
	e.onTile += onTile ? 1 : 0;
	e.naive += naive ? 1 : 0;
}

void hypoBegin(const BattleUnit *unit, const char *ctx, int spotNow)
{
	if (!hypoLos())
	{
		return;
	}
	hypoStack.emplace_back();
	HypoCtx &c = hypoStack.back();
	c.ctx = ctx;
	c.unit = unit;
	c.spotNow = spotNow;
	c.rec = recordNo;
	++hypoCtxSums[ctx].begun;
}

void hypoEnd(const BattleUnit *unit, const char *ctx, bool ok, const Position &at, int score)
{
	if (!hypoLos())
	{
		return;
	}
	if (hypoStack.empty() || hypoStack.back().ctx != ctx || hypoStack.back().unit != unit)
	{
		Log(LOG_INFO) << "[AITRACE] {\"ai2g\":\"mismatch\",\"ctx\":\"" << ctx << "\",\"rec\":" << recordNo << ",\"open\":" << hypoStack.size() << "}";
		return;
	}
	HypoCtx c = hypoStack.back();
	hypoStack.pop_back();
	HypoCtxSum &cs = hypoCtxSums[ctx];
	++cs.ended;
	int changed = 0;
	for (const auto &e : c.entries)
	{
		changed += hypoChanged(e) ? 1 : 0;
	}
	cs.entries += (long long)c.entries.size();
	cs.entriesChanged += changed;
	if (!changed)
	{
		return;
	}
	++cs.changed;
	// every entry of a search that changed: the bench re-ranks the search as D1 would have scored it
	std::ostringstream s;
	s << "[AITRACE] {\"ai2g\":\"" << ctx << "\",\"rec\":" << c.rec << ",\"unit\":" << (unit ? unit->getId() : -1)
		<< ",\"side\":" << (unit ? (int)unit->getFaction() : -1) << ",\"spot\":" << c.spotNow << ",\"ok\":" << (ok ? 1 : 0)
		<< ",\"at\":[" << at.x << "," << at.y << "," << at.z << "],\"score\":" << score << ",\"e\":[";
	bool first = true;
	for (const auto &e : c.entries)
	{
		// x y z scored score old new tOld tNew pre D P ambOld ambNew calls unknown onTile naive
		s << (first ? "" : ",") << "[" << e.pos.x << "," << e.pos.y << "," << e.pos.z << "," << (e.scored ? 1 : 0) << "," << e.score << ","
			<< e.oldN << "," << e.newN << "," << e.tOld << "," << e.tNew << "," << (e.pre == INT_MIN ? -999999 : e.pre) << "," << e.scaleD << ","
			<< e.scaleP << "," << e.ambOld << "," << e.ambNew << "," << e.calls << "," << e.unknown << "," << e.onTile << "," << e.naive << "]";
		first = false;
	}
	s << "]}";
	Log(LOG_INFO) << s.str();
}

void hypoAmbushNode(const Position &pos, bool oldAccept)
{
	if (!hypoLos() || hypoStack.empty())
	{
		return;
	}
	HypoCtx &c = hypoStack.back();
	c.entries.emplace_back();
	c.entries.back().pos = pos;
	c.entries.back().ambOld = oldAccept ? 1 : 0;
}

void hypoPre(const Position &pos, int score)
{
	if (!hypoLos() || hypoStack.empty())
	{
		return;
	}
	hypoEntryAt(hypoStack.back(), pos).pre = score;
}

void hypoScale(const Position &pos, int distanceToTarget, int proposedDistance)
{
	if (!hypoLos() || hypoStack.empty())
	{
		return;
	}
	HypoEntry &e = hypoEntryAt(hypoStack.back(), pos);
	e.scaleD = distanceToTarget;
	e.scaleP = proposedDistance;
}

HypoTag::HypoTag(const char *tag) : prev(hypoTagNow)
{
	hypoTagNow = tag;
}

HypoTag::~HypoTag()
{
	hypoTagNow = prev;
}

HypoOld::HypoOld() : prev(hypoOldNow)
{
	hypoOldNow = true;
}

HypoOld::~HypoOld()
{
	hypoOldNow = prev;
}

bool foeR2()
{
	// R2: the bench by its switch (OXCE_AI_FOE_R2=1), a game run of this build by the option
	static const bool on = harness() ? rawOn("OXCE_AI_FOE_R2") : (Options::oxceBetterAi && Options::oxceBetterAiFoe);
	return on;
}

bool fairFor(int side)
{
	return fairKnowledge() || (foeR2() && side == FACTION_HOSTILE);
}

int fairKnowledge()
{
	static const int on = param("OXCE_AI_FAIR_KNOWLEDGE", 0) == 1 ? 1 : 0;
	return on;
}

bool meleeFirepointApproach()
{
	static const bool on = param("OXCE_AI_MELEE_FIREPOINT_APPROACH", 0) == 1;
	return on;
}

namespace
{
int fairRec = -1;
std::set<std::tuple<std::string, int, int>> fairLogged;
int fairGeoN[5] = {0, 0, 0, 0, 0};
std::set<int> fairGeoTargets;
bool fairGeoAny = false;

std::string fairPos(const Position &p)
{
	std::ostringstream s;
	s << "[" << p.x << "," << p.y << "," << p.z << "]";
	return s.str();
}

}



void fairNote(const BattleUnit *unit, const BattleUnit *target, const char *cons, int kind, const Position &known, const Position &now)
{
	if (!fairKnowledge())
	{
		return;
	}
	if (fairRec != recordNo)
	{
		fairRec = recordNo;
		fairLogged.clear();
	}
	if (!fairLogged.insert(std::make_tuple(std::string(cons), target ? target->getId() : -1, kind)).second)
	{
		return;
	}
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"rec\":" << recordNo << ",\"unit\":" << (unit ? unit->getId() : -1)
		<< ",\"side\":" << (unit ? (int)unit->getFaction() : -1) << ",\"cons\":\"" << cons << "\",\"kind\":" << kind
		<< ",\"target\":" << (target ? target->getId() : -1) << ",\"tside\":" << (target ? (int)target->getFaction() : -1)
		<< ",\"since\":" << (target && unit ? target->getTurnsSinceSpottedByFaction(unit->getFaction()) : -1)
		<< ",\"known\":" << fairPos(known) << ",\"now\":" << fairPos(now) << "}";
}

void fairDecision(SavedBattleGame *save, const BattleUnit *unit, const BattleAction &action)
{
	if (!fairKnowledge() || !unit)
	{
		return;
	}
	const UnitFaction side = unit->getFaction();
	// gate 12: an aim at the current place of a target the AI knows only at another place, or knows at no place
	BattleUnit *target = unit->getAIModule() ? unit->getAIModule()->getTarget() : nullptr;
	if (target && !target->isOut())
	{
		Position kp;
		int kd = 0;
		const int kind = fairPlace(save, unit, target, kp, kd);
		if (kind != 0)
		{
			Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"aim\":" << recordNo << ",\"unit\":" << unit->getId() << ",\"side\":" << (int)side
				<< ",\"target\":" << target->getId() << ",\"kind\":" << kind << ",\"act\":" << (int)action.type
				<< ",\"to\":" << fairPos(action.target) << ",\"known\":" << fairPos(kp) << ",\"now\":" << fairPos(target->getPosition())
				<< ",\"oracle\":" << (action.target == target->getPosition() ? 1 : 0)
				<< ",\"seenNow\":" << (fairSeenNow(save, side, target) ? 1 : 0) << "}";
		}
	}
	// gate 5: enemies the side has on its visible lists now, remembered elsewhere than they stand
	int vis = 0, visOff = 0;
	std::ostringstream off;
	for (const auto *bu : *save->getUnits())
	{
		if (bu->getFaction() == side || bu->isOut() || !fairSeenNow(save, side, bu))
		{
			continue;
		}
		++vis;
		Position p;
		int d = 0;
		if (!bu->getAiSeen(side, p, d) || p != bu->getPosition())
		{
			++visOff;
			off << (off.tellp() > 0 ? "," : "") << bu->getId();
		}
	}
	if (visOff)
	{
		Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"vis\":" << recordNo << ",\"side\":" << (int)side << ",\"n\":" << vis << ",\"off\":[" << off.str() << "]}";
	}
	// h7: the voxel tests that met a moved unit since the last record
	if (fairGeoAny)
	{
		std::ostringstream ts;
		for (int id : fairGeoTargets)
		{
			ts << (ts.tellp() > 0 ? "," : "") << id;
		}
		Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"vgeo\":" << recordNo << ",\"unit\":" << unit->getId() << ",\"side\":" << (int)side
			<< ",\"trueBody\":" << (AiKnownPlace::trueBody() ? 1 : 0)
			<< ",\"trueHit\":" << fairGeoN[0] << ",\"badPart\":" << fairGeoN[1] << ",\"skipHit\":" << fairGeoN[2]
			<< ",\"skipBadPart\":" << fairGeoN[3] << ",\"virtHit\":" << fairGeoN[4] << ",\"targets\":[" << ts.str() << "]}";
		for (auto &n : fairGeoN)
		{
			n = 0;
		}
		fairGeoTargets.clear();
		fairGeoAny = false;
	}
}

void fairGeo(int what, const BattleUnit *target)
{
	if (what < 0 || what > 4)
	{
		return;
	}
	++fairGeoN[what];
	fairGeoAny = true;
	if (target)
	{
		fairGeoTargets.insert(target->getId());
	}
}

void fairProbe(const BattleUnit *unit, const BattleUnit *target, const Position &known, const BattleUnit *occupant)
{
	if (!fairKnowledge())
	{
		return;
	}
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"probe\":" << recordNo << ",\"unit\":" << (unit ? unit->getId() : -1)
		<< ",\"side\":" << (unit ? (int)unit->getFaction() : -1) << ",\"target\":" << (target ? target->getId() : -1)
		<< ",\"tside\":" << (target ? (int)target->getFaction() : -1) << ",\"known\":" << fairPos(known)
		<< ",\"now\":" << (target ? fairPos(target->getPosition()) : fairPos(Position(-1, -1, -1)))
		<< ",\"occ\":" << (occupant ? occupant->getId() : -1) << "}";
}

void fairSaveCheck(SavedBattleGame *save)
{
	static const bool on = fairKnowledge() && param("OXCE_AI_FAIR_SAVECHECK", 0) == 1;
	if (!on)
	{
		return;
	}
	int units = 0, seen = 0, mismatch = 0, entries = 0;
	for (auto *bu : *save->getUnits())
	{
		std::vector<int> expect;
		bool any = false;
		for (int f = 0; f < FACTION_MAX; ++f)
		{
			Position p(-1, -1, -1);
			int d = -1;
			const bool has = bu->getAiSeen((UnitFaction)f, p, d);
			any = any || has;
			entries += has ? 1 : 0;
			if (has)
			{
				expect.insert(expect.end(), { p.x, p.y, p.z, d });
			}
			else
			{
				expect.insert(expect.end(), { -1, -1, -1, -1 });
			}
		}
		YAML::YamlRootNodeWriter writer;
		bu->save(writer.toBase(), save->getMod()->getScriptGlobal());
		const YAML::YamlString text = writer.emit();
		YAML::YamlRootNodeReader reader(text, "fair savecheck");
		std::vector<int> back;
		reader.toBase().useIndex().tryRead("aiSeen", back);
		++units;
		seen += any ? 1 : 0;
		if (any ? back != expect : !back.empty())
		{
			++mismatch;
			Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"savediff\":" << bu->getId() << ",\"want\":" << expect.size() << ",\"got\":" << back.size() << "}";
		}
	}
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"savecheck\":1,\"turn\":" << save->getTurn() << ",\"side\":" << (int)save->getSide()
		<< ",\"units\":" << units << ",\"seen\":" << seen << ",\"entries\":" << entries << ",\"mismatch\":" << mismatch << "}";
}



namespace
{
int fairSelRec = -1;
std::set<std::tuple<std::string, int>> fairSelLogged;
std::set<std::string> fairPickLogged;


const char *fairStateName(int state)
{
	switch (state)
	{
	case FAIR_CURRENT: return "current";
	case FAIR_LAST_SEEN: return "last";
	case FAIR_UNKNOWN: return "unknown";
	case FAIR_CHEAT: return "cheat";
	default: return "legacy";
	}
}
}



void fairSel(const BattleUnit *unit, const BattleUnit *target, const char *cons, int state, int oldPass, int newPass,
	const char *used, const Position &mem)
{
	if (!fairKnowledge() || !unit || !target)
	{
		return;
	}
	if (fairSelRec != recordNo)
	{
		fairSelRec = recordNo;
		fairSelLogged.clear();
		fairPickLogged.clear();
	}
	if (!fairSelLogged.insert(std::make_tuple(std::string(cons), target->getId())).second)
	{
		return;
	}
	const bool hidden = state == FAIR_LAST_SEEN || state == FAIR_UNKNOWN;
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"sel\":" << recordNo << ",\"unit\":" << unit->getId() << ",\"side\":" << (int)unit->getFaction()
		<< ",\"upos\":" << fairPos(unit->getPosition()) << ",\"cons\":\"" << cons << "\",\"target\":" << target->getId()
		<< ",\"tside\":" << (int)target->getFaction() << ",\"state\":\"" << fairStateName(state) << "\""
		<< ",\"since\":" << target->getTurnsSinceSpottedByFaction(unit->getFaction())
		<< ",\"mem\":" << (state == FAIR_UNKNOWN ? fairPos(Position(-1, -1, -1)) : fairPos(mem)) << ",\"now\":" << fairPos(target->getPosition())
		<< ",\"memEq\":" << (state != FAIR_UNKNOWN && mem == target->getPosition() ? 1 : 0)
		<< ",\"oldPass\":" << oldPass << ",\"newPass\":" << newPass << ",\"used\":\"" << used << "\""
		<< ",\"hid\":" << (hidden && std::strcmp(used, "now") == 0 ? 1 : 0) << ",\"nested\":" << (AiKnownPlace::any() ? 1 : 0) << "}";
}

void fairPick(const BattleUnit *unit, const BattleUnit *target, const char *cons, int state, const char *used, int tally)
{
	if (!fairKnowledge() || !unit)
	{
		return;
	}
	if (fairSelRec != recordNo)
	{
		fairSelRec = recordNo;
		fairSelLogged.clear();
		fairPickLogged.clear();
	}
	if (!fairPickLogged.insert(std::string(cons)).second)
	{
		return;
	}
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"pick\":" << recordNo << ",\"unit\":" << unit->getId() << ",\"side\":" << (int)unit->getFaction()
		<< ",\"cons\":\"" << cons << "\",\"target\":" << (target ? target->getId() : -1) << ",\"state\":\"" << fairStateName(state) << "\""
		<< ",\"used\":\"" << used << "\",\"tally\":" << tally << ",\"hid\":"
		<< ((state == FAIR_LAST_SEEN || state == FAIR_UNKNOWN) && std::strcmp(used, "now") == 0 ? 1 : 0) << "}";
}

void fairDeny(const SavedBattleGame *save, const BattleUnit *target, int side, const char *reason, const int *mem, bool change,
	const BattleUnit *observer, int a, int b)
{
	if (!fairKnowledge() || !target)
	{
		return;
	}
	SavedBattleGame *s = const_cast<SavedBattleGame *>(save);
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"deny\":" << recordNo << ",\"turn\":" << (s ? s->getTurn() : -1)
		<< ",\"cur\":" << (s ? (int)s->getSide() : -1) << ",\"side\":" << side << ",\"target\":" << target->getId()
		<< ",\"tside\":" << (int)target->getFaction() << ",\"reason\":\"" << (reason ? reason : "?") << "\""
		<< ",\"mem\":" << fairPos(Position(mem[0], mem[1], mem[2])) << ",\"md\":" << mem[3] << ",\"chg\":" << (change ? 1 : 0)
		<< ",\"tpos\":" << fairPos(target->getPosition()) << ",\"tdir\":" << target->getDirection() << ",\"tout\":" << (target->isOut() ? 1 : 0)
		<< ",\"obs\":" << (observer ? observer->getId() : -1) << ",\"oside\":" << (observer ? (int)observer->getFaction() : -1)
		<< ",\"opos\":" << (observer ? fairPos(observer->getPosition()) : fairPos(Position(-1, -1, -1)))
		<< ",\"oout\":" << (observer ? (observer->isOut() ? 1 : 0) : -1)
		<< ",\"a\":" << a << ",\"b\":" << b
		<< ",\"since\":" << (side >= 0 && side < FACTION_MAX ? target->getTurnsSinceSpottedByFaction((UnitFaction)side) : -1)
		<< ",\"seenNow\":" << (s && side >= 0 && side < FACTION_MAX && fairSeenNow(s, (UnitFaction)side, target) ? 1 : 0)
		<< ",\"cheat\":" << (s && s->isCheating() ? 1 : 0) << "}";
}

void fairWrite(const SavedBattleGame *save, const BattleUnit *target, int side, const char *reason, const int *old, const int *now,
	const BattleUnit *observer, int a, int b, const char *basis)
{
	if (!fairKnowledge() || !target)
	{
		return;
	}
	// OBSERVATION_FOV / OBSERVATION_REACTION -> reason OBSERVATION (first sighting) or OBSERVATION_UPDATE, via FOV / REACTION
	std::string r = reason ? reason : "?";
	std::string via;
	if (r.compare(0, 12, "OBSERVATION_") == 0)
	{
		via = r.substr(12);
		r = old[0] >= 0 ? "OBSERVATION_UPDATE" : "OBSERVATION";
	}
	SavedBattleGame *s = const_cast<SavedBattleGame *>(save);
	const BattleUnit *sel = s ? s->getSelectedUnit() : nullptr;
	Log(LOG_INFO) << "[AITRACE] {\"ai2h\":1,\"mw\":" << recordNo << ",\"turn\":" << (s ? s->getTurn() : -1)
		<< ",\"cur\":" << (s ? (int)s->getSide() : -1) << ",\"side\":" << side << ",\"target\":" << target->getId()
		<< ",\"tside\":" << (int)target->getFaction() << ",\"reason\":\"" << r << "\",\"via\":\"" << via << "\""
		<< ",\"old\":" << fairPos(Position(old[0], old[1], old[2])) << ",\"od\":" << old[3]
		<< ",\"new\":" << fairPos(Position(now[0], now[1], now[2])) << ",\"nd\":" << now[3]
		<< ",\"tpos\":" << fairPos(target->getPosition()) << ",\"tdir\":" << target->getDirection() << ",\"tout\":" << (target->isOut() ? 1 : 0)
		<< ",\"obs\":" << (observer ? observer->getId() : -1) << ",\"oside\":" << (observer ? (int)observer->getFaction() : -1)
		<< ",\"opos\":" << (observer ? fairPos(observer->getPosition()) : fairPos(Position(-1, -1, -1)))
		<< ",\"oout\":" << (observer ? (observer->isOut() ? 1 : 0) : -1)
		<< ",\"a\":" << a << ",\"b\":" << b
		<< ",\"since\":" << (side >= 0 && side < FACTION_MAX ? target->getTurnsSinceSpottedByFaction((UnitFaction)side) : -1)
		<< ",\"seenNow\":" << (s && side >= 0 && side < FACTION_MAX && fairSeenNow(s, (UnitFaction)side, target) ? 1 : 0)
		<< ",\"cheat\":" << (s && s->isCheating() ? 1 : 0) << ",\"sel\":" << (sel ? sel->getId() : -1)
		<< ",\"basis\":\"" << (basis ? basis : "") << "\"}";
}

#endif

}

}
