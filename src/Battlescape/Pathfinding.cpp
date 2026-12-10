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
#include <list>
#include <algorithm>
#include "Pathfinding.h"
#include "PathfindingOpenSet.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleUnit.h"
#include "../Engine/Options.h"
#include "../fmath.h"
#include "BattlescapeGame.h"
#include "AiProbe.h"
#include "CollapsePilot.h"
#include "../Engine/Logger.h"
#include <optional>
#include <chrono>
#include <climits>
#include <queue>

namespace OpenXcom
{

constexpr int Pathfinding::dir_x[Pathfinding::dir_max];
constexpr int Pathfinding::dir_y[Pathfinding::dir_max];
constexpr int Pathfinding::dir_z[Pathfinding::dir_max];

int Pathfinding::red = 3;
int Pathfinding::yellow = 10;
int Pathfinding::green = 4;

/**
 * Sets up a Pathfinding.
 * @param save pointer to SavedBattleGame object.
 */
Pathfinding::Pathfinding(SavedBattleGame *save) : _save(save), _unit(0), _pathPreviewed(false), _strafeMove(false)
{
	_size = _save->getMapSizeXYZ();
	// Initialize one node per tile
	_nodes.reserve(_size);
	for (int i = 0; i < _size; ++i)
	{
		_nodes.push_back(PathfindingNode(_save->getTileCoords(i)));
	}
}

/**
 * Deletes the Pathfinding.
 * @internal This is required to be here because it requires the PathfindingNode class definition.
 */
Pathfinding::~Pathfinding()
{
	// Nothing more to do here.
}

/**
 * Gets the Node on a given position on the map.
 * @param pos Position.
 * @return Pointer to node.
 */
PathfindingNode *Pathfinding::getNode(Position pos)
{
	return &_nodes[_save->getTileIndex(pos)];
}

/**
 * Calculates the final position of path if possible.
 * @param unit Unit taking the path.
 * @param endPosition The position we want to reach.
 */
std::optional<Position> Pathfinding::tryCalculateFinalPosition(Position endPosition,
															const BattleUnit* unit,
															BattleActionMove bam,
															const BattleUnit* missileTarget)
{
	const int size = bam != BAM_MISSILE ? unit->getArmor()->getSize() : 1;

	// i'm DONE with these out of bounds errors.
	if (endPosition.x > _save->getMapSizeX() - size
		|| endPosition.y > _save->getMapSizeY() - size
		|| endPosition.x < 0 || endPosition.y < 0)
		return {};

	Position startPosition = unit->getPosition();
	MovementType movementType = getMovementType(unit, missileTarget, bam);

	const Tile* destinationTile = _save->getTile(endPosition);

	// check if destination is not blocked
	if (isBlocked(_unit, destinationTile, O_FLOOR, bam, missileTarget)
		|| isBlocked(_unit, destinationTile, O_OBJECT, bam, missileTarget))
		return {};

	// the following check avoids that the unit walks behind the stairs if we click behind the stairs to make it go up the stairs.
	// it only works if the unit is on one of the 2 tiles on the stairs, or on the tile right in front of the stairs.
	if (isOnStairs(startPosition, endPosition))
	{
		endPosition.z++;
		destinationTile = _save->getTile(endPosition);
	}
	while (endPosition.z != _save->getMapSizeZ() && destinationTile->getTerrainLevel() == -24)
	{
		endPosition.z++;
		destinationTile = _save->getTile(endPosition);
	}
	// make sure we didn't just try to adjust the Z of our destination outside the map
	// this occurs in rare circumstances where an object has terrainLevel -24 on the top floor
	// and is considered passable terrain for whatever reason (usually bigwall type objects)
	if (endPosition.z == _save->getMapSizeZ())
	{
		return {}; // Icarus is a bad role model for XCom soldiers.
	}
	if (movementType != MT_FLY && bam != BAM_MISSILE)
	{
		// check if we have floor, else lower destination (for non flying units only, because otherwise they never reached this place)
		while (canFallDown(destinationTile, size) && !(size == 1 && destinationTile->hasLadder()))
		{
			endPosition.z--;
			destinationTile = _save->getTile(endPosition);
		}
	}
	// check if destination is not blocked
	if (isBlocked(_unit, destinationTile, O_FLOOR, bam, missileTarget) || isBlocked(_unit, destinationTile, O_OBJECT, bam, missileTarget))
		return {};

	return destinationTile->getPosition();
}

/**
 * AMBUSH_NEGATIVE_MEMO_V2 (bench, AIModule::setupAmbush): the destination calculate() would hand to its search - the asked
 * position after tryCalculateFinalPosition (stairs and -24 floors lift it, a walker over empty air drops to the ground) - or
 * none when calculate() would refuse before any search. tryCalculateFinalPosition checks blocking against the member _unit,
 * which only calculate() sets, so it is set to the asking unit here and given back after: nothing else is touched.
 * @param unit Unit taking the path.
 * @param endPosition The position asked for.
 * @param bam The move type.
 * @return The final position, or none.
 */
std::optional<Position> Pathfinding::finalPositionFor(BattleUnit *unit, Position endPosition, BattleActionMove bam)
{
	BattleUnit *const was = _unit;
	_unit = unit;
	const auto finalPosition = tryCalculateFinalPosition(endPosition, unit, bam, nullptr);
	_unit = was;
	return finalPosition;
}

/**
 * Calculates the shortest path.
 * @param unit Unit taking the path.
 * @param endPosition The position we want to reach.
 * @param missileTarget Target of the path.
 * @param maxTUCost Maximum time units the path can cost.
 */
void Pathfinding::calculate(BattleUnit *unit, Position endPosition, BattleActionMove bam, const BattleUnit *missileTarget, int maxTUCost)
{
	// the determinism hunt (OXCE_AI_TRACE_PATH, bench builds only): every path asked for and what came back, on any return
	static const bool trace = AiProbe::param("OXCE_AI_TRACE_PATH", 0) > 0;
	// both watchers are built in place (emplace with arguments, copying forbidden): emplace(Trace{...}) would destroy the temporary
	// at once and report the previous ask's answer as this one's, then report again on return - every ask twice
	struct Trace
	{
		Pathfinding *pf; BattleUnit *unit; Position from, to; int bam, maxTU;
		Trace(Pathfinding *p, BattleUnit *u, Position f, Position t, int b, int m) : pf(p), unit(u), from(f), to(t), bam(b), maxTU(m) {}
		Trace(const Trace &) = delete;
		Trace &operator=(const Trace &) = delete;
		~Trace()
		{
			Log(LOG_INFO) << "[AIPATH] unit=" << unit->getId() << " from=" << from << " to=" << to << " bam=" << bam << " max=" << maxTU
				<< " len=" << pf->_path.size() << " start=" << pf->getStartDirection() << " tu=" << pf->_totalTUCost.time;
		}
	};
	std::optional<Trace> traced;
	if (trace && AiProbe::active())
	{
		traced.emplace(this, unit, unit->getPosition(), endPosition, (int)bam, maxTUCost);
	}
	// the pathfinding profile (OXCE_AI_PATHPROF, bench builds only): the ask, its answer's fingerprint and its time, on any return
	struct Ask
	{
		Pathfinding *pf; const BattleUnit *unit; Position from, to; int bam; const BattleUnit *missile; int maxTU; int algo;
		std::chrono::steady_clock::time_point t0; const void *site;
		Ask(Pathfinding *p, const BattleUnit *u, Position f, Position t, int b, const BattleUnit *m, int mt, const void *s)
			: pf(p), unit(u), from(f), to(t), bam(b), missile(m), maxTU(mt), algo(0), t0(std::chrono::steady_clock::now()), site(s) {}
		Ask(const Ask &) = delete;
		Ask &operator=(const Ask &) = delete;
		~Ask()
		{
			unsigned long long h = 1469598103934665603ULL;
			auto mix = [&h](long long v) { for (int i = 0; i < 8; ++i) h = (h ^ (unsigned long long)((v >> (i * 8)) & 0xff)) * 1099511628211ULL; };
			for (int d : pf->_path) mix(d);
			mix(pf->_totalTUCost.time); mix(pf->_totalTUCost.energy); mix(pf->_strafeMove ? 1 : 0);
			mix(pf->_teleportDestination ? pf->_teleportDestination->x + pf->_teleportDestination->y * 1000 + pf->_teleportDestination->z * 1000000 : -1);
			const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
			AiProbe::pathAsk(1, algo, unit, from, to, bam, missile, maxTU, unit->getTimeUnits(), unit->getEnergy(), h,
				(int)pf->_path.size(), pf->_totalTUCost.time, ns, site);
		}
	};
	std::optional<Ask> asked;
	if (AiProbe::pathProf())
	{
		asked.emplace(this, unit, unit->getPosition(), endPosition, (int)bam, missileTarget, maxTUCost, __builtin_return_address(0));
	}
	_totalTUCost = {};
	_path.clear();
	_expanded = 0;
	_unit = unit;
	_atDestination = false;
	_teleportDestination.reset();

	const auto finalPosition = tryCalculateFinalPosition(endPosition, unit, bam, missileTarget);
	if (!finalPosition)
		return;

	endPosition = *finalPosition;
	Position startPosition = unit->getPosition();
	// "the unit already stands there" is told apart from "no path" (both leave the path empty)
	_atDestination = missileTarget == 0 && startPosition == endPosition;

	// Strafing move allowed only to adjacent squares on same z. "Same z" rule mainly to simplify walking render.
	_strafeMove = bam == BAM_STRAFE && (startPosition.z == endPosition.z) &&
							(abs(startPosition.x - endPosition.x) <= 1) && (abs(startPosition.y - endPosition.y) <= 1);

	if (_strafeMove)
	{
		int direction = -1;
		vectorToDirection(endPosition - startPosition, direction);
		if (direction == -1 || std::min(abs(8 + direction - _unit->getDirection()), std::min( abs(_unit->getDirection() - direction), abs(8 + _unit->getDirection() - direction))) > 2)
		{
			// Strafing backwards-ish currently unsupported, turn it off and continue.
			_strafeMove = false;
		}
		else if (getTUCost(startPosition, direction, _unit, 0, bam).cost.time == INVALID_MOVE_COST)
		{
			// we can't reach in one step
			_strafeMove = false;
		}
	}

	const bool sneak = Options::sneakyAI && unit->getFaction() == FACTION_HOSTILE;

	// look for a possible fast and accurate bresenham path and skip A*
	// a banned first step (REPEATED_BLOCKED_STEP_V1, bench): the straight path is refused and A* goes round it
	if (bresenhamPath(startPosition, endPosition, bam, missileTarget, sneak) && (_bannedFirst.empty() || _path.empty() || !bannedFirst(_path.front())))
	{
		// R2: the direct route obeys the asked limit as A* does; refused, it leaves the answer to A*
		// only where the caller asked for a limit of its own (below the default 1000): the player's click, the panic walk and
		// the AI executor ask with the default and keep the direct route as before
		const bool overLimit = AiProbe::r2Foe(unit) && bam != BAM_MISSILE && maxTUCost >= 0 && maxTUCost < 1000
			&& _totalTUCost.time > maxTUCost;
		if (!overLimit)
		{
			std::reverse(_path.begin(), _path.end()); //paths are stored in reverse order
			if (asked)
			{
				asked->algo = 1;
			}
			return;
		}
		abortPath();
	}
	else
	{
		abortPath(); // if bresenham failed, we shouldn't keep the path it was attempting, in case A* fails too.
	}

	if (missileTarget != 0 && maxTUCost == -1 && bam == BAM_MISSILE) // pathfinding for missile
	{
		maxTUCost = 10000;
	}
	// Now try through A*.
	_searchCap = maxTUCost;
	if (!aStarPath(startPosition, endPosition, bam, missileTarget, sneak, maxTUCost))
	{
		abortPath();
		if (asked)
		{
			asked->algo = 3;
		}
	}
	else if (asked)
	{
		asked->algo = 2;
	}
}

/**
 * AMBUSH_NEGATIVE_MEMO_V1 (bench, AIModule::setupAmbush): the tiles the last calculate() closed when its A* ran out of open
 * nodes. aStarPath resets every node, pops the open list until it is empty and marks each popped node checked, so after a
 * failure the checked nodes are every tile the unit can reach from where it stands under that search's costs - and a tile
 * outside them has no path for the same unit, start and move type. Empty unless the last search failed in A* (expanded nodes
 * and no path: a destination refused before the search leaves the flags of an older one) and every closed tile cost under
 * half the cap: near the cap another search's order could close a tile at another cost and push or drop a neighbour
 * differently, so the closed set would not be the whole reachable component. These guards are what AIModule::setupAmbush's
 * memo relies on: loosening one changes what it may remember and needs that memo's acceptance again.
 * @return A flag per tile index, or empty.
 */
std::vector<char> Pathfinding::closedTiles() const
{
	std::vector<char> out;
	if (_expanded == 0 || getStartDirection() != -1)
	{
		return out;
	}
	out.assign(_nodes.size(), 0);
	for (size_t i = 0; i < _nodes.size(); ++i)
	{
		if (_nodes[i].isChecked())
		{
			if (_nodes[i].getTUCost(false).time * 2 > _searchCap)
			{
				out.clear();
				return out;
			}
			out[i] = 1;
		}
	}
	return out;
}

/**
 * R2 enemy's ambush (AIModule::setupAmbush_r2): the tiles the last calculate() closed when its A* ran out of open nodes. Every
 * neighbour a closed node offered by a valid step (getTUCost) was closed already, put on the open list (and so closed, the list ended
 * empty) or turned away for its cost while in no list; the A* notes those and a banned first step. With no ban and every node turned
 * away closed later, the closed set holds the start and every tile one valid step from a closed tile - all the unit can reach from
 * where it stands, in any order and under any cap; a tile outside has no path for the same unit, start and move type (the straight
 * route takes only valid getTUCost steps). Empty when the last search found a path, did not run A*, banned a first step or left a
 * node turned away for its cost unclosed.
 * @return A flag per tile index, or empty.
 */
std::vector<char> Pathfinding::componentTiles() const
{
	std::vector<char> out;
	if (_expanded == 0 || getStartDirection() != -1 || _refusedFirst)
	{
		return out;
	}
	for (const PathfindingNode *n : _costRefused)
	{
		if (!n->isChecked())
		{
			return out;
		}
	}
	out.assign(_nodes.size(), 0);
	for (size_t i = 0; i < _nodes.size(); ++i)
	{
		out[i] = _nodes[i].isChecked() ? 1 : 0;
	}
	return out;
}

/**
 * Calculates teleport destination.
 * @param unit Unit taking the path.
 * @param endPosition The position we want to reach.
 * @return Position to teleport.
 */
void Pathfinding::calculateTeleportDestination(BattleUnit* unit, Position endPosition, BattleActionMove bam)
{
	_totalTUCost = {};
	_path.clear();
	_unit = unit;
	_teleportDestination.reset();

	_teleportDestination = tryCalculateFinalPosition(endPosition, unit, bam, nullptr);
}

std::optional<Position> Pathfinding::getTeleportDestination() const noexcept
{
	return _teleportDestination;
}

/**
 * Calculates the shortest path using a simple A-Star algorithm.
 * The unit information and movement type must have already been set.
 * The path information is set only if a valid path is found.
 * @param startPosition The position to start from.
 * @param endPosition The position we want to reach.
 * @param missileTarget Target of the path.
 * @param sneak Is the unit sneaking?
 * @param maxTUCost Maximum time units the path can cost.
 * @return True if a path exists, false otherwise.
 */
bool Pathfinding::aStarPath(Position startPosition, Position endPosition, BattleActionMove bam, const BattleUnit *missileTarget, bool sneak, int maxTUCost)
{
	// reset every node, so we have to check them all
	for (auto& pn : _nodes)
	{
		pn.reset();
	}
	_costRefused.clear(); // componentTiles: this search's own record
	_refusedFirst = false;

	// start position is the first one in our "open" list
	PathfindingNode *start = getNode(startPosition);
	start->connect({}, 0, 0, endPosition);
	PathfindingOpenSet openList;
	openList.push(start);
	bool missile = (bam == BAM_MISSILE);
	// if the open list is empty, we've reached the end
	while (!openList.empty())
	{
		PathfindingNode *currentNode = openList.pop();
		++_expanded;
		Position const &currentPos = currentNode->getPosition();
		currentNode->setChecked();
		if (currentPos == endPosition) // We found our target.
		{
			_path.clear();
			PathfindingNode *pf = currentNode;
			while (pf->getPrevNode())
			{
				_path.push_back(pf->getPrevDir());
				pf = pf->getPrevNode();
			}
			// U1 A* TOTAL TU COST (clean1: always in the bench): _totalTUCost holds the last neighbour the loop below tried,
			// not this path; the terminal node's cost is the path's (every node on its chain was closed when it connected the
			// next one)
			if (AiProbe::astarCostFix() || AiProbe::r2Foe(_unit))
			{
				_totalTUCost = currentNode->getTUCost(missile);
			}
			return true;
		}

		// Try all reachable neighbours.
		for (int direction = 0; direction < 10; direction++)
		{
			if (!_bannedFirst.empty() && currentNode == start && bannedFirst(direction))
			{
				_refusedFirst = true; // componentTiles
				continue;
			}
			PathfindingStep r = getTUCost(currentPos, direction, _unit, missileTarget, bam);
			if (r.cost.time == INVALID_MOVE_COST) // Skip unreachable / blocked
				continue;

			Position nextPos = r.pos;
			if (sneak && _save->getTile(nextPos)->getVisible()) r.cost.time *= 2; // avoid being seen
			PathfindingNode *nextNode = getNode(nextPos);
			if (nextNode->isChecked()) // Our algorithm means this node is already at minimum cost.
				continue;
			if (AiProbe::r2Foe(_unit) && !pathCostFits(currentNode->getTUCost(missile), r.cost, r.penalty)) // R2: no wrap-around
			{
				if (!nextNode->inOpenSet())
					_costRefused.push_back(nextNode); // componentTiles
				continue;
			}
			_totalTUCost = currentNode->getTUCost(missile) + r.cost + r.penalty;
			// If this node is unvisited or has only been visited from inferior paths...
			if ((!nextNode->inOpenSet() || nextNode->getTUCost(missile).time > _totalTUCost.time) && _totalTUCost.time <= maxTUCost)
			{
				nextNode->connect(_totalTUCost, currentNode, direction, endPosition);
				openList.push(nextNode);
			}
			else if (!nextNode->inOpenSet())
			{
				_costRefused.push_back(nextNode); // componentTiles: over the cap
			}
		}
	}
	// Unable to reach the target
	return false;
}

/**
 * Gets the TU cost to move from 1 tile to the other (ONE STEP ONLY).
 * But also updates the endPosition, because it is possible
 * the unit goes upstairs or falls down while walking.
 * @param startPosition The position to start from.
 * @param direction The direction we are facing.
 * @param endPosition The position we want to reach.
 * @param unit The unit moving.
 * @param missileTarget The target unit used for BAM_MISSILE.
 * @param bam What move type is required (one special case is BAM_MISSILE)?
 * @return TU cost or 255 if movement is impossible.
 */
PathfindingStep Pathfinding::getTUCost(Position startPosition, int direction, const BattleUnit *unit, const BattleUnit *missileTarget, BattleActionMove bam) const
{
	Position pos;
	directionToVector(direction, &pos);
	pos += startPosition;

	const MovementType movementType = getMovementType(unit, missileTarget, bam);
	const Armor* armor =  unit->getArmor();
	const int size = armor->getSize() - 1;
	const int numberOfParts = armor->getTotalSize();
	int maskOfPartsGoingUp = 0x0;
	int maskOfPartsHoleUp = 0x0;
	int maskOfPartsGoingDown = 0x0;
	int maskOfPartsFalling = 0x0;
	int maskOfPartsFlying = 0x0;
	int maskOfPartsGround = 0x0;
	int maskOfPartsClimb = 0x0;
	int maskArmor = size ? 0xF : 0x1;

	// OXCE-HD (armor crushTerrain): the walls and objects this step breaks; isBlocked lets them through for this call only
	struct CrushScope { bool &on; bool was; ~CrushScope() { on = was; } } crushScope{ _crushOn, _crushOn };
	_crushStep.clear();
	_crushOn = armor->getCrushTerrain() > 0 && bam != BAM_MISSILE && movementType != MT_FLY;

	Position offsets[4] =
	{
		{ 0, 0, 0 },
		{ 1, 0, 0 },
		{ 0, 1, 0 },
		{ 1, 1, 0 },
	};
	const Tile* startTile[4] = { };
	const Tile* aboveStart[4] = { };
	const Tile* belowStart[4] = { };
	const Tile* destinationTile[4] = { };
	const Tile* aboveDestination[4] = { };
	const Tile* belowDestination[4] = { };

	// init variables
	for (int i = 0; i < numberOfParts; ++i)
	{
		const Tile* st = _save->getTile(startPosition + offsets[i]);
		const Tile* dt = _save->getTile(pos + offsets[i]);
		if (!st || !dt)
		{
			return {{INVALID_MOVE_COST, 0}};
		}
		startTile[i] = st;
		aboveStart[i] = _save->getAboveTile(st);
		belowStart[i] = _save->getBelowTile(st);
		destinationTile[i] = dt;
		aboveDestination[i] = _save->getAboveTile(dt);
		belowDestination[i] = _save->getBelowTile(dt);
	}

	// check move up or down
	for (int i = 0; i < numberOfParts; ++i)
	{
		const int maskCurrentPart = 1 << i;
		const bool checkClimbing = (i == 0) && (numberOfParts == 1) &&  movementType != MT_FLY;

		if (direction < DIR_UP && startTile[i]->getTerrainLevel() > - 16)
		{
			// check if we can go this way
			if (isBlockedDirection(unit, startTile[i], direction, bam, missileTarget))
				return {{INVALID_MOVE_COST, 0}};
			if (startTile[i]->getTerrainLevel() - destinationTile[i]->getTerrainLevel() > 8)
				return {{INVALID_MOVE_COST, 0}};
		}

		// if we are on a stairs try to go up a level
		if (direction < DIR_UP && startTile[i]->getTerrainLevel() <= -16 && aboveDestination[i] && !aboveDestination[i]->hasNoFloor(_save))
		{
			maskOfPartsGoingUp |= maskCurrentPart;
		}
		else if (direction < DIR_UP && movementType != MT_FLY && belowDestination[i] && canFallDown(destinationTile[i]) && belowDestination[i]->getTerrainLevel() <= -12)
		{
			maskOfPartsGoingDown |= maskCurrentPart;
		}
		else if (bam != BAM_MISSILE && movementType == MT_FLY)
		{
			// 2 or more voxels poking into this tile = no go
			BattleUnit* overlaping = destinationTile[i]->getOverlappingUnit(_save, TUO_IGNORE_SMALL);
			if (overlaping && overlaping != unit)
			{
				return {{INVALID_MOVE_COST, 0}};
			}
		}

		if (aboveStart[i] && aboveStart[i]->hasNoFloor(_save))
		{
			maskOfPartsHoleUp |= maskCurrentPart;
		}
		// check if we have floor, else fall down
		if (movementType != MT_FLY && canFallDown(startTile[i]))
		{
			if (!checkClimbing || (!startTile[i]->hasLadder() && !(direction < DIR_UP && belowStart[i] && belowStart[i]->hasLadder() && !canFallDown(destinationTile[i]))))
			{
				maskOfPartsFalling |= maskCurrentPart;
			}
		}
		if (movementType != MT_FLY && checkClimbing && direction >= DIR_UP && startTile[i]->hasLadder())
		{
			//TODO: need check interaction with GravLift and other corner cases
			maskOfPartsClimb |= maskCurrentPart;
		}
		if (movementType == MT_FLY && (canFallDown(startTile[i]) || canFallDown(destinationTile[i])))
		{
			maskOfPartsFlying |= maskCurrentPart;
		}
		if (direction != DIR_DOWN && !canFallDown(destinationTile[i]))
		{
			maskOfPartsGround |= maskCurrentPart;
		}
	}

	const bool triedStairs = (maskOfPartsGoingUp != 0 && ((maskOfPartsGoingUp | maskOfPartsHoleUp) == maskArmor));
	const bool triedStairsDown = (maskOfPartsGround == 0 && ((maskOfPartsGoingDown | maskOfPartsFalling) == maskArmor));
	const bool fallingDown = (maskOfPartsFalling == maskArmor);
	const bool flying =  (maskOfPartsFlying == maskArmor);
	const bool climb = (maskOfPartsClimb == maskArmor) && (bam != BAM_MISSILE);

	if (movementType != MT_FLY && fallingDown)
	{
		if (direction != DIR_DOWN)
		{
			return {{INVALID_MOVE_COST, 0}}; //cannot walk on air
		}
	}

	for (int i = 0; i < numberOfParts; ++i)
	{
		if (triedStairs)
		{
			destinationTile[i] = aboveDestination[i];
		}
		else if (direction != DIR_DOWN && triedStairsDown)
		{
			destinationTile[i] = belowDestination[i];
		}

		// check if the destination tile can be walked over
		if (isBlocked(unit, destinationTile[i], O_FLOOR, bam, missileTarget) || isBlocked(unit, destinationTile[i], O_OBJECT, bam, missileTarget))
		{
			return {{INVALID_MOVE_COST, 0}};
		}
	}

	// don't let tanks phase through doors.
	if (size)
	{
		const Tile* t = destinationTile[3];
		if ((t->isDoor(O_NORTHWALL)) ||
			(t->isDoor(O_WESTWALL)))
		{
			return {{INVALID_MOVE_COST, 0}};
		}
	}

	// pre-calculate fire penalty (to make it consistent for 2x2 units)
	int firePenaltyCost = 0;
	if (unit->getFaction() != FACTION_PLAYER &&
		unit->avoidsFire())
	{
		for (int i = 0; i < numberOfParts; ++i)
		{
			if (destinationTile[i]->getFire() > 0)
			{
				firePenaltyCost = FIRE_PREVIEW_MOVE_COST; // try to find a better path, but don't exclude this path entirely.
			}
		}
	}


	// calculate cost and some final checks
	int totalCost = 0;

	for (int i = 0; i < numberOfParts; ++i)
	{
		int cost = 0;
		bool upperLevel = destinationTile[i]->getPosition().z > startTile[i]->getPosition().z;
		bool sameLevel = destinationTile[i]->getPosition().z == startTile[i]->getPosition().z;
		if (direction < DIR_UP && sameLevel)
		{
			// check if we can go this way
			if (isBlockedDirection(unit, startTile[i], direction, bam, missileTarget))
				return {{INVALID_MOVE_COST, 0}};
			if (startTile[i]->getTerrainLevel() - destinationTile[i]->getTerrainLevel() > 8)
				return {{INVALID_MOVE_COST, 0}};
		}
		else if (direction >= DIR_UP && !triedStairsDown)
		{
			// check if we can go up or down through gravlift or fly
			if (validateUpDown(unit, startTile[i]->getPosition(), direction, (bam == BAM_MISSILE)))
			{
				if (climb)
				{
					int minCost = INVALID_MOVE_COST;
					auto calcMin = [&](bool ladder, TilePart p)
					{
						if (ladder)
						{
							int value = startTile[i]->getTUCost(p, movementType);
							minCost = std::min(minCost, value ? value : DEFAULT_MOVE_FLY_COST);
						}
					};

					calcMin(startTile[i]->hasLadderOnObject(), O_OBJECT);
					calcMin(startTile[i]->hasLadderOnNorthWall(), O_NORTHWALL);
					calcMin(startTile[i]->hasLadderOnWestWall(), O_WESTWALL);

					if (minCost >= INVALID_MOVE_COST)
					{
						return {{INVALID_MOVE_COST, 0}};
					}
					cost = minCost;
				}
				else
				{
					cost = DEFAULT_MOVE_FLY_COST; // vertical movement by flying suit or grav lift
				}
			}
			else
			{
				return {{INVALID_MOVE_COST, 0}};
			}
		}
		if (upperLevel)
		{
			startTile[i] = _save->getAboveTile(startTile[i]);

			if (direction < DIR_UP)
			{
				// check if we can go this way
				if (isBlockedDirection(unit, startTile[i], direction, bam, missileTarget))
					return {{INVALID_MOVE_COST, 0}};
				if (startTile[i]->getTerrainLevel() - destinationTile[i]->getTerrainLevel() > 8)
					return {{INVALID_MOVE_COST, 0}};
			}
		}

		int wallCounter = 0;
		int wallTmp = 0;
		int wallcost = 0; // walking through rubble walls, but don't charge for walking diagonally through doors (which is impossible),
						// they're a special case unto themselves, if we can walk past them diagonally, it means we can go around,
						// as there is no wall blocking us.
		if ((direction == 0 || direction == 7 || direction == 1) && !startTile[i]->hasLadderOnNorthWall())
		{
			wallTmp = partCost(unit, startTile[i], O_NORTHWALL, movementType);
			if (wallTmp > 0)
			{
				wallcost += wallTmp;
				wallCounter += 1;
			}
		}
		if (!triedStairsDown && (direction == 2 || direction == 1 || direction == 3) && !destinationTile[i]->hasLadderOnWestWall())
		{
			wallTmp = partCost(unit, destinationTile[i], O_WESTWALL, movementType);
			if (wallTmp > 0)
			{
				wallcost += wallTmp;
				wallCounter += 1;
			}
		}
		if (!triedStairsDown && (direction == 4 || direction == 3 || direction == 5) && !destinationTile[i]->hasLadderOnNorthWall())
		{
			wallTmp = partCost(unit, destinationTile[i], O_NORTHWALL, movementType);
			if (wallTmp > 0)
			{
				wallcost += wallTmp;
				wallCounter += 1;
			}
		}
		if ((direction == 6 || direction == 5 || direction == 7) && !startTile[i]->hasLadderOnWestWall())
		{
			wallTmp = partCost(unit, startTile[i], O_WESTWALL, movementType);
			if (wallTmp > 0)
			{
				wallcost += wallTmp;
				wallCounter += 1;
			}
		}

		// "average" cost: https://openxcom.org/forum/index.php?topic=12589.0
		if (wallCounter > 0)
		{
			wallcost /= wallCounter;
		}

		// for backward compatiblity (100 + 100 + 100 > 255) or for (255 + 10 > 255)
		if (wallcost >= INVALID_MOVE_COST)
		{
			return {{INVALID_MOVE_COST, 0}};
		}

		// if we don't want to fall down and there is no floor, we can't know the TUs so it's default to 4
		if (direction < DIR_UP && !triedStairsDown && destinationTile[i]->hasNoFloor(0))
		{
			cost = DEFAULT_MOVE_COST;
		}

		// calculate the cost by adding floor walk cost and object walk cost
		if (direction < DIR_UP)
		{
			cost += destinationTile[i]->getTUCost(O_FLOOR, movementType);
			if (!triedStairsDown && !triedStairs && destinationTile[i]->getMapData(O_OBJECT) && !destinationTile[i]->hasLadderOnObject())
			{
				cost += partCost(unit, destinationTile[i], O_OBJECT, movementType);
			}
			if (cost == 0)
			{
				// some mods have broken tiles with 0 move cost, as it could be problematic for the engine, we override it to default cost.
				cost = DEFAULT_MOVE_COST;
			}
			// climbing up a level costs one extra
			if (upperLevel)
			{
				cost++;
			}
		}

		// diagonal walking (uneven directions) costs 50% more tu's
		if (direction < DIR_UP && direction & 1)
		{
			cost = (int)((double)cost * 1.5);
		}

		cost += wallcost;

		// TFTD thing: underwater tiles on fire or filled with smoke cost 2 TUs more for whatever reason.
		if (_save->getDepth() > 0 && (destinationTile[i]->getFire() > 0 || destinationTile[i]->getSmoke() > 0))
		{
			cost += 2;
		}

		if (missileTarget && destinationTile[i]->getUnit())
		{
			BattleUnit *unitHere = destinationTile[i]->getUnit();
			if (unitHere != missileTarget && !unitHere->isOut())
			{
				if (unitHere->getFaction() == unit->getFaction())
				{
					return {{INVALID_MOVE_COST, 0}}; // consider any tile occupied by a friendly as being blocked
				}
				else if (unit->getUnitRules() && unitHere->getTurnsSinceSpottedByFaction(unit->getFaction()) <= unit->getUnitRules()->getIntelligence())
				{
					return {{INVALID_MOVE_COST, 0}}; // consider any tile occupied by a known unit that isn't our target as being blocked
				}
			}
		}

		// Strafing costs +1 for forwards-ish or sidewards, propose +2 for backwards-ish directions
		// Maybe if flying then it makes no difference?
		if (_strafeMove && bam == BAM_STRAFE)
		{
			if (unit->getDirection() != direction)
			{
				cost += 1;
			}
		}

		// cap move cost to given limit
		cost = std::min(cost, +MAX_MOVE_COST);

		totalCost += cost;
	}

	// because unit move up or down we adjust final position
	if (triedStairs)
	{
		pos.z++;
	}
	else if (direction != DIR_DOWN && triedStairsDown)
	{
		pos.z--;
	}

	// for bigger sized units, check the path between parts in an X shape at the end position
	if (size)
	{
		totalCost /= numberOfParts;
		const Tile *originTile = _save->getTile(pos + Position(1,1,0));
		const Tile *finalTile = _save->getTile(pos);
		int tmpDirection = 7;
		if (isBlockedDirection(unit, originTile, tmpDirection, bam, missileTarget))
			return {{INVALID_MOVE_COST, 0}};
		if (!triedStairsDown && abs(originTile->getTerrainLevel() - finalTile->getTerrainLevel()) > 10)
			return {{INVALID_MOVE_COST, 0}};
		originTile = _save->getTile(pos + Position(1,0,0));
		finalTile = _save->getTile(pos + Position(0,1,0));
		tmpDirection = 5;
		if (isBlockedDirection(unit, originTile, tmpDirection, bam, missileTarget))
			return {{INVALID_MOVE_COST, 0}};
		if (!triedStairsDown && abs(originTile->getTerrainLevel() - finalTile->getTerrainLevel()) > 10)
			return {{INVALID_MOVE_COST, 0}};
	}

	// OXCE-HD (armor crushTerrain): each part the step breaks costs extra, whatever the unit's size
	totalCost += (int)_crushStep.size() * armor->getCrushCost();


	if (bam == BAM_MISSILE)
	{
		return { { }, { }, pos };
	}

	if (direction == DIR_DOWN && fallingDown)
	{
		return { { }, { firePenaltyCost, 0 }, pos };
	}

	const int costDiv = 100 * 100 * 100;
	ArmorMoveCost cost = { totalCost, totalCost };

	cost *= unit->getMoveCostBase();

	if (climb)
	{
		cost *= unit->getMoveCostBaseClimb();
	}
	else if (flying)
	{
		cost *= unit->getMoveCostBaseFly();
	}
	else
	{
		cost *= unit->getMoveCostBaseNormal();
	}

	if (direction >= Pathfinding::DIR_UP)
	{
		if (climb)
		{
			if (direction == Pathfinding::DIR_UP)
			{
				cost *= armor->getMoveCostClimbUp();
			}
			else
			{
				cost *= armor->getMoveCostClimbDown();
			}
		}
		else if (flying)
		{
			if (direction == Pathfinding::DIR_UP)
			{
				cost *= armor->getMoveCostFlyUp();
			}
			else
			{
				cost *= armor->getMoveCostFlyDown();
			}
		}
		else
		{
			//unit use GravLift
			cost *= armor->getMoveCostGravLift();
		}
	}
	else if (bam == BAM_NORMAL)
	{
		if (flying)
		{
			cost *= armor->getMoveCostFlyWalk();
		}
		else
		{
			cost *= armor->getMoveCostWalk();
		}
	}
	else if (bam == BAM_RUN)
	{
		if (flying)
		{
			cost *= armor->getMoveCostFlyRun();
		}
		else
		{
			cost *= armor->getMoveCostRun();
		}
	}
	else if (bam == BAM_STRAFE)
	{
		if (flying)
		{
			cost *= armor->getMoveCostFlyStrafe();
		}
		else
		{
			cost *= armor->getMoveCostStrafe();
		}
	}
	else if (bam == BAM_SNEAK)
	{
		//no flight
		cost *= armor->getMoveCostSneak();
	}
	else
	{
		assert(false && "Unreachable code in pathfinding cost");
	}

	const int timeCost = Mod::EXTENDED_MOVEMENT_COST_ROUNDING == 0 ? (cost.TimePercent) / costDiv :
		                 Mod::EXTENDED_MOVEMENT_COST_ROUNDING == 1 ? (cost.TimePercent + (costDiv / 2)) / costDiv :
		                                                             (cost.TimePercent - 1 + (costDiv / 2)) / costDiv;

	const int energyCost = Mod::EXTENDED_MOVEMENT_COST_ROUNDING == 0 ? (cost.EnergyPercent) / costDiv :
		                   Mod::EXTENDED_MOVEMENT_COST_ROUNDING == 1 ? (cost.EnergyPercent + (costDiv / 2)) / costDiv :
		                                                               (cost.EnergyPercent - 1 + (costDiv / 2)) / costDiv;

	return { { Clamp(timeCost, 1, INVALID_MOVE_COST - 1), Clamp(energyCost, 0, INVALID_MOVE_COST) }, { firePenaltyCost, 0 }, pos };
}

/**
 * Checks whether a path is ready and gives the first direction.
 * @return Direction where the unit needs to go next, -1 if it's the end of the path.
 */
int Pathfinding::getStartDirection() const
{
	if (_path.empty()) return -1;
	return _path.back();
}

/**
 * Dequeues the next path direction. Ie returns the direction and removes it from queue.
 * @return Direction where the unit needs to go next, -1 if it's the end of the path.
 */
int Pathfinding::dequeuePath()
{
	if (_path.empty()) return -1;
	int last_element = _path.back();
	_path.pop_back();
	return last_element;
}

/**
 * PATROL_NO_PATH_CAUSE (bench, passive, AIModule::patrolReuseProbe): would calculate(unit, to, BAM_NORMAL) find a path if
 * the units of the given kinds did not block? Leaves no path and the known occupant's hit count as they were; the node flags
 * and the expanded count are this search's, so the caller searches the real way again after its probes.
 * @param unit Unit taking the path.
 * @param to The position asked for.
 * @param ignore IGNORE_* flags.
 * @param expanded Gets the nodes the search's A* closed (0 after a straight path or a refusal).
 * @return 1 a path, 0 the search found none, -1 refused before searching.
 */
int Pathfinding::probeReach(BattleUnit *unit, Position to, int ignore, int &expanded)
{
	const int hits = _knownOccupantHits;
	_probeIgnore = ignore;
	int found = -1;
	if (finalPositionFor(unit, to, BAM_NORMAL))
	{
		calculate(unit, to, BAM_NORMAL);
		found = _path.empty() ? 0 : 1;
	}
	expanded = _expanded;
	abortPath();
	_probeIgnore = 0;
	_knownOccupantHits = hits;
	return found;
}

/**
 * STALE_REACH_SHADOW (bench, passive, AIModule::setupPatrol's STALE check): does calculate(unit, to, BAM_NORMAL) have a path,
 * asked by a search of its own. The same destination rule (finalPositionFor), steps (getTUCost, banned first steps, sneak
 * doubling) and cap as calculate's A*, but best-first by g + weight * 4 * distance and on its own arrays: the path, the
 * nodes, the expanded count and the known occupant's hits stay calculate's. A found path is one that exists under the cap,
 * but calculate's A* is not sure to find it: a fall costs nothing, so A* may close a tile above its least cost for good.
 * The path counts as found only while its cost plus the guess drops its steps left unpaid fits the cap (then A* reaches
 * the target too); otherwise 2.
 * When the open list runs out, every tile joined to the start by steps was taken unless the cap dropped one: if no dropped
 * tile stayed unreached, A* (the same steps from the same start) cannot reach the target either. calculate's straight path
 * (bresenhamPath) is not asked: its steps are the same getTUCost steps under stricter rules but under no cap, so when it finds
 * a path this search finds one too or drops a tile on it - 1 or 2, never 0. EXACT_STALE_REACH_V1 hands 2, 3 and anything it
 * cannot prove to the full search.
 * @param unit Unit taking the path.
 * @param to The position asked for.
 * @param weight Multiplier of the distance guess (calculate's A* orders by 4 * g + 4 * distance, no weight here repeats it).
 * @param expanded Gets the nodes it closed.
 * @param cost Gets the found path's TU cost, -1 without one.
 * @return 1 found, 0 none, 2 undecided (the cap dropped a tile it never reached, or the path found is too near the cap for
 * A* to be sure of it), 3 not asked (the unit stands on the
 * destination: calculate gives an empty path there, which its callers read as none), -1 refused before searching.
 */
int Pathfinding::witnessReach(BattleUnit *unit, Position to, int weight, int &expanded, int &cost)
{
	expanded = 0;
	cost = -1;
	const int hits = _knownOccupantHits;
	const auto fin = finalPositionFor(unit, to, BAM_NORMAL);
	_knownOccupantHits = hits;
	if (!fin)
	{
		return -1;
	}
	const Position end = *fin;
	if (end == unit->getPosition())
	{
		return 3;
	}
	const bool sneak = Options::sneakyAI && unit->getFaction() == FACTION_HOSTILE;
	const int cap = 1000;
	std::vector<int> g(_nodes.size(), INT_MAX);
	std::vector<char> closed(_nodes.size(), 0);
	std::vector<int> prev(_nodes.size(), -1);
	std::vector<int> dropped;
	typedef std::pair<int, int> Item; // guess, tile index
	std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
	auto guess = [&](const Position &p) { return weight * (int)(4 * Position::distance(end, p)); };
	const int startIdx = _save->getTileIndex(unit->getPosition());
	g[startIdx] = 0;
	open.push({guess(unit->getPosition()), startIdx});
	bool found = false;
	while (!open.empty())
	{
		const int i = open.top().second;
		open.pop();
		if (closed[i])
		{
			continue;
		}
		closed[i] = 1;
		++expanded;
		const Position pos = _nodes[i].getPosition();
		if (pos == end)
		{
			cost = g[i];
			found = true;
			break;
		}
		for (int direction = 0; direction < 10; direction++)
		{
			if (!_bannedFirst.empty() && i == startIdx && bannedFirst(direction))
				continue;
			PathfindingStep r = getTUCost(pos, direction, unit, 0, BAM_NORMAL);
			if (r.cost.time == INVALID_MOVE_COST)
				continue;
			if (sneak && _save->getTile(r.pos)->getVisible()) r.cost.time *= 2;
			const int j = _save->getTileIndex(r.pos);
			if (closed[j])
				continue;
			const int t = g[i] + r.cost.time + r.penalty.time;
			if (t > cap)
			{
				dropped.push_back(j);
				continue;
			}
			if (t < g[j])
			{
				g[j] = t;
				prev[j] = i;
				open.push({t + guess(r.pos), j});
			}
		}
	}
	_knownOccupantHits = hits;
	if (found)
	{
		// calculate's A* closes a tile for good, and its order 4 * g + guess is not consistent: a fall costs nothing yet the
		// guess drops. A tile on this path can close up to the guess drop its steps did not pay for above its cost here, so
		// A* still reaches the target under the cap when 4 * cost plus those unpaid drops stays within 4 * cap
		auto guessA = [&](int k) { return (int)(Sint16)(4 * Position::distance(end, _nodes[k].getPosition())); };
		int unpaid = 0;
		for (int k = _save->getTileIndex(end); prev[k] >= 0; k = prev[k])
		{
			unpaid += std::max(0, guessA(prev[k]) - guessA(k) - 4 * (g[k] - g[prev[k]]));
		}
		return 4 * cost + unpaid <= 4 * cap ? 1 : 2;
	}
	for (int j : dropped)
	{
		if (!closed[j])
		{
			return 2;
		}
	}
	return 0;
}

/**
 * EXACT_STALE_REACH_V1 (bench, AIModule::setupPatrol's STALE check): the state calculate(unit, ..., BAM_NORMAL) and abortPath()
 * would leave when witnessReach answered in their place - no path, no cost, no teleport or strafe, the unit set. The expanded
 * count is 0 as after a straight path, so closedTiles() gives nothing; the nodes keep an older search's flags, which nothing
 * reads without a calculate of its own first.
 * @param unit Unit the check was for.
 */
void Pathfinding::settleWitness(BattleUnit *unit)
{
	_totalTUCost = {};
	_path.clear();
	_expanded = 0;
	_unit = unit;
	_atDestination = false;
	_teleportDestination.reset();
	_strafeMove = false;
}

/**
 * Aborts the current path. Clears the path vector.
 */
void Pathfinding::abortPath()
{
	_atDestination = false;
	_totalTUCost = {};
	_path.clear();
	_teleportDestination.reset();
}

/**
 * The last calculate() was asked for the tile the unit stands on (an empty path that is not a refusal).
 */
bool Pathfinding::atDestination() const
{
	return _atDestination;
}

/**
 * Gets movement type of unit or movement of missile.
 * @param unit Unit we check path for.
 * @param missileTarget Target of missile in case of `BAM_MISSILE
 * @return `MT_FLY` if we have `missileTarget` other wise `unit` move type.
 */
MovementType Pathfinding::getMovementType(const BattleUnit *unit, const BattleUnit *missileTarget, BattleActionMove bam) const
{
	if (missileTarget)
	{
		return MT_FLY;
	}
	else
	{
		if (bam == BAM_SNEAK)
		{
			return MT_WALK;
		}
		else
		{
			return unit->getMovementType();
		}
	}
}

/**
 * Determines whether a certain part of a tile blocks movement.
 * @param tile Specified tile, can be a null pointer.
 * @param part Part of the tile.
 * @param missileTarget Target for a missile.
 * @return True if the movement is blocked.
 */
bool Pathfinding::isBlocked(const BattleUnit *unit, const Tile *tile, const int part, BattleActionMove bam, const BattleUnit *missileTarget, int bigWallExclusion) const
{
	if (tile == 0) return true; // probably outside the map here

	MovementType movementType = getMovementType(unit, missileTarget, bam);

	if (part == O_BIGWALL)
	{
		if (tile->getMapData(O_OBJECT) &&
			tile->getMapData(O_OBJECT)->getBigWall() != 0 &&
			tile->getMapData(O_OBJECT)->getBigWall() <= BIGWALLNWSE &&
			tile->getMapData(O_OBJECT)->getBigWall() != bigWallExclusion)
			return !crushes(unit, tile, O_OBJECT); // blocking part (unless the step breaks it: armor crushTerrain)
		else
			return false;
	}
	if (part == O_WESTWALL)
	{
		if (tile->getMapData(O_OBJECT) &&
			(tile->getMapData(O_OBJECT)->getBigWall() == BIGWALLWEST ||
			tile->getMapData(O_OBJECT)->getBigWall() == BIGWALLWESTANDNORTH) &&
			!crushes(unit, tile, O_OBJECT))
			return true; // blocking part
		Tile *tileWest = _save->getTile(tile->getPosition() + Position(-1, 0, 0));
		if (!tileWest) return true;	// do not look outside of map
		if (tileWest->getMapData(O_OBJECT) &&
			(tileWest->getMapData(O_OBJECT)->getBigWall() == BIGWALLEAST ||
			tileWest->getMapData(O_OBJECT)->getBigWall() == BIGWALLEASTANDSOUTH) &&
			!crushes(unit, tileWest, O_OBJECT))
			return true; // blocking part
	}
	if (part == O_NORTHWALL)
	{
		if (tile->getMapData(O_OBJECT) &&
			(tile->getMapData(O_OBJECT)->getBigWall() == BIGWALLNORTH ||
			 tile->getMapData(O_OBJECT)->getBigWall() == BIGWALLWESTANDNORTH) &&
			!crushes(unit, tile, O_OBJECT))
			return true; // blocking part
		Tile *tileNorth = _save->getTile(tile->getPosition() + Position(0, -1, 0));
		if (!tileNorth)
			return true; // do not look outside of map
		if (tileNorth->getMapData(O_OBJECT) &&
			(tileNorth->getMapData(O_OBJECT)->getBigWall() == BIGWALLSOUTH ||
			 tileNorth->getMapData(O_OBJECT)->getBigWall() == BIGWALLEASTANDSOUTH) &&
			!crushes(unit, tileNorth, O_OBJECT))
			return true; // blocking part
	}
	if (part == O_FLOOR)
	{
		// PATROL_NO_PATH_CAUSE (bench, probeReach only): the kinds of units let through fall to the terrain checks below
		if (tile->getUnit() && !(_probeIgnore & IGNORE_ALL_UNITS))
		{
			BattleUnit *u = tile->getUnit();
			if (u == unit || u == missileTarget || u->isOut())
				return false;
			if (unit && !(_probeIgnore & (unit->getFaction() == u->getFaction() ? IGNORE_OWN : IGNORE_SEEN)))
			{
				if (unit->getFaction() == FACTION_PLAYER && u->getVisible())
					return true; // player know all visible units
				if (unit->getFaction() == u->getFaction())
					return true;
				if (AiProbe::upstreamSpot())
				{
					// UPSTREAM_SPOT (clean1: always in the bench, upstream 6ee48e7d1): the side knows every unit it spotted this turn
					if (u->getTurnsSinceSpottedByFaction(unit->getFaction()) == 0)
						return true;
				}
				else if (unit->getFaction() == FACTION_HOSTILE &&
					std::find(unit->getUnitsSpottedThisTurn().begin(), unit->getUnitsSpottedThisTurn().end(), u) != unit->getUnitsSpottedThisTurn().end())
					return true;
				// KNOWN_OCCUPANT_PATH_V1 (bench): the target the AI already aims at here, spotted by its side this turn
				if (u == _knownOccupant && unit == _knownOccupantFor && bam != BAM_MISSILE)
				{
					++_knownOccupantHits;
					return true;
				}
			}
		}
		else if (tile->hasNoFloor(0) && movementType != MT_FLY) // this whole section is devoted to making large units not take part in any kind of falling behaviour
		{
			Position pos = tile->getPosition();
			while (pos.z >= 0)
			{
				Tile *t = _save->getTile(pos);
				BattleUnit *u = (_probeIgnore & IGNORE_ALL_UNITS) ? 0 : t->getUnit();

				if (u != 0 && u != unit)
				{
					// don't let large units fall on other units
					if (unit && unit->isBigUnit())
					{
						return true;
					}
					// don't let any units fall on large units
					if (u != unit && u != missileTarget && !u->isOut() && u->isBigUnit())
					{
						return true;
					}
				}
				// not gonna fall any further, so we can stop checking.
				if (!t->hasNoFloor(0))
				{
					break;
				}
				pos.z--;
			}
		}
	}
	// missiles can't pathfind through closed doors.
	{
		TilePart tp = (TilePart)part;
		if (missileTarget != 0 && tile->getMapData(tp) &&
			(tile->isDoor(tp) ||
			(tile->isUfoDoor(tp) &&
			!tile->isUfoDoorOpen(tp))))
		{
			return true;
		}
	}
	if (tile->getTUCost(part, movementType) == Pathfinding::INVALID_MOVE_COST)
		return part == O_FLOOR || !crushes(unit, tile, (TilePart)part); // blocking part (unless the step breaks it: armor crushTerrain)
	return false;
}

/**
 * OXCE-HD (armor crushTerrain): can the unit break this part by driving through it? Only the player's own move
 * (not the AI: an alien, a panicking unit or the bench's bot - their paths and costs stay as they were), only a wall
 * or an object of armor up to the unit's crushTerrain; never a door, a mission objective (any special tile type:
 * UFO parts recovered after the mission too), a base module, an explosive part or a grav lift.
 * @param unit The walking unit.
 * @param tile The tile of the part.
 * @param part The wall or the object.
 * @return True, if the unit may break it.
 */
bool Pathfinding::canCrush(const BattleUnit *unit, const Tile *tile, TilePart part) const
{
	if (!unit || !tile || part == O_FLOOR || part >= O_MAX)
		return false;
	const int limit = unit->getArmor()->getCrushTerrain();
	if (limit <= 0)
		return false;
	const MapData *md = tile->getMapData(part);
	if (!md || md->isDoor() || md->isUFODoor() || md->isGravLift() || md->isBaseModule()
		|| md->getSpecialType() != TILE || md->getExplosive() > 0)
		return false;
	// a tree trunk is harder with the building collapse on (Options::oxceHdTrunkArmor): the tank pushes it as a melee hit
	const int armor = CollapsePilot::trunkArmor(md, CollapsePilot::TRUNK_MELEE);
	if (armor >= 255 || armor > limit)
		return false;
	return unit->getFaction() == FACTION_PLAYER
		&& _save->getBattleGame() && _save->getBattleGame()->getPanicHandled()
		&& !AiProbe::botTurn(_save);
}

/**
 * Does the step getTUCost is asking about break this part? Notes it (once) in the step's list if so.
 */
bool Pathfinding::crushes(const BattleUnit *unit, const Tile *tile, TilePart part) const
{
	if (!_crushOn || !canCrush(unit, tile, part))
		return false;
	const std::pair<Position, TilePart> p(tile->getPosition(), part);
	if (std::find(_crushStep.begin(), _crushStep.end(), p) == _crushStep.end())
		_crushStep.push_back(p);
	return true;
}

/**
 * The move cost of a part for getTUCost: 0 for a blocking part the step breaks (its price is the armor's crushCost).
 */
int Pathfinding::partCost(const BattleUnit *unit, const Tile *tile, TilePart part, MovementType movementType) const
{
	const int cost = tile->getTUCost(part, movementType);
	if (cost == INVALID_MOVE_COST && crushes(unit, tile, part))
		return 0;
	return cost;
}

/**
 * Determines whether going from one tile to another blocks movement.
 * @param unit Unit that move.
 * @param startTile The tile to start from.
 * @param direction The direction we are facing.
 * @param bam Move type.
 * @param missileTarget Target for a missile.
 * @return True if the movement is blocked.
 */
bool Pathfinding::isBlockedDirection(const BattleUnit *unit, const Tile *startTile, const int direction, BattleActionMove bam, const BattleUnit *missileTarget) const
{

	// check if the difference in height between start and destination is not too high
	// so we can not jump to the highest part of the stairs from the floor
	// stairs terrainlevel goes typically -8 -16 (2 steps) or -4 -12 -20 (3 steps)
	// this "maximum jump height" is therefore set to 8

	const Position currentPosition = startTile->getPosition();
	static const Position oneTileNorth = Position(0, -1, 0);
	static const Position oneTileEast = Position(1, 0, 0);
	static const Position oneTileSouth = Position(0, 1, 0);
	static const Position oneTileWest = Position(-1, 0, 0);

	switch(direction)
	{
	case 0:	// north
		if (isBlocked(unit, startTile, O_NORTHWALL, bam, missileTarget)) return true;
		break;
	case 1: // north-east
		if (isBlocked(unit, startTile,O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileNorth + oneTileEast),O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast),O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast),O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast), O_BIGWALL, bam, missileTarget, BIGWALLNESW)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileNorth), O_BIGWALL, bam, missileTarget, BIGWALLNESW)) return true;
		break;
	case 2: // east
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast), O_WESTWALL, bam, missileTarget)) return true;
		break;
	case 3: // south-east
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast), O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth + oneTileEast), O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth + oneTileEast), O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileEast), O_BIGWALL, bam, missileTarget, BIGWALLNWSE)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_BIGWALL, bam, missileTarget, BIGWALLNWSE)) return true;
		break;
	case 4: // south
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_NORTHWALL, bam, missileTarget)) return true;
		break;
	case 5: // south-west
		if (isBlocked(unit, startTile, O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth), O_BIGWALL, bam, missileTarget, BIGWALLNESW)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileWest), O_BIGWALL, bam, missileTarget, BIGWALLNESW)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileSouth + oneTileWest), O_NORTHWALL, bam, missileTarget)) return true;
		break;
	case 6: // west
		if (isBlocked(unit, startTile, O_WESTWALL, bam, missileTarget)) return true;
		break;
	case 7: // north-west
		if (isBlocked(unit, startTile, O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, startTile, O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileWest), O_NORTHWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileNorth), O_WESTWALL, bam, missileTarget)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileNorth), O_BIGWALL, bam, missileTarget, BIGWALLNWSE)) return true;
		if (isBlocked(unit, _save->getTile(currentPosition + oneTileWest), O_BIGWALL, bam, missileTarget, BIGWALLNWSE)) return true;
		break;
	}

	return false;
}

/**
 * Determines whether going from one tile to another blocks movement.
 * @param unit Unit that move.
 * @param startTile The tile to start from.
 * @param direction The direction we are facing.
 */
bool Pathfinding::isBlockedDirection(const BattleUnit *unit, Tile *startTile, const int direction) const
{
	return isBlockedDirection(unit, startTile, direction, BAM_NORMAL, nullptr);
}

/**
 * Determines whether a unit can fall down from this tile.
 * We can fall down here, if the tile does not exist, the tile has no floor
 * the current position is higher than 0, if there is no unit standing below us.
 * @param here The current tile.
 * @return True if a unit can fall down.
 */
bool Pathfinding::canFallDown(const Tile *here) const
{
	if (here->getPosition().z == 0)
		return false;

	return here->hasNoFloor(_save);
}

/**
 * Determines whether a unit can fall down from this tile.
 * We can fall down here, if the tile does not exist, the tile has no floor
 * the current position is higher than 0, if there is no unit standing below us.
 * @param here The current tile.
 * @param size The size of the unit.
 * @return True if a unit can fall down.
 */
bool Pathfinding::canFallDown(const Tile *here, int size) const
{
	for (int x = 0; x != size; ++x)
	{
		for (int y = 0; y != size; ++y)
		{
			Position checkPos = here->getPosition() + Position(x,y,0);
			Tile *checkTile = _save->getTile(checkPos);
			if (!canFallDown(checkTile))
				return false;
		}
	}

	return true;
}

/**
 * Determines whether the unit is going up a stairs.
 * @param startPosition The position to start from.
 * @param endPosition The position we wanna reach.
 * @return True if the unit is going up a stairs.
 */
bool Pathfinding::isOnStairs(Position startPosition, Position endPosition) const
{
	//condition 1 : endposition has to the south a terrainlevel -16 object (upper part of the stairs)
	if (_save->getTile(endPosition + Position(0, 1, 0)) && _save->getTile(endPosition + Position(0, 1, 0))->getTerrainLevel() == -16)
	{
		// condition 2 : one position further to the south there has to be a terrainlevel -8 object (lower part of the stairs)
		if (_save->getTile(endPosition + Position(0, 2, 0)) && _save->getTile(endPosition + Position(0, 2, 0))->getTerrainLevel() != -8)
		{
			return false;
		}

		// condition 3 : the start position has to be on either of the 3 tiles to the south of the endposition
		if (startPosition == endPosition + Position(0, 1, 0) || startPosition == endPosition + Position(0, 2, 0) || startPosition == endPosition + Position(0, 3, 0))
		{
			return true;
		}
	}

	// same for the east-west oriented stairs.
	if (_save->getTile(endPosition + Position(1, 0, 0)) && _save->getTile(endPosition + Position(1, 0, 0))->getTerrainLevel() == -16)
	{
		if (_save->getTile(endPosition + Position(2, 0, 0)) && _save->getTile(endPosition + Position(2, 0, 0))->getTerrainLevel() != -8)
		{
			return false;
		}
		if (startPosition == endPosition + Position(1, 0, 0) || startPosition == endPosition + Position(2, 0, 0) || startPosition == endPosition + Position(3, 0, 0))
		{
			return true;
		}
	}

	//TFTD stairs 1 : endposition has to the south a terrainlevel -18 object (upper part of the stairs)
	if (_save->getTile(endPosition + Position(0, 1, 0)) && _save->getTile(endPosition + Position(0, 1, 0))->getTerrainLevel() == -18)
	{
		// condition 2 : one position further to the south there has to be a terrainlevel -8 object (lower part of the stairs)
		if (_save->getTile(endPosition + Position(0, 2, 0)) && _save->getTile(endPosition + Position(0, 2, 0))->getTerrainLevel() != -12)
		{
			return false;
		}

		// condition 3 : the start position has to be on either of the 3 tiles to the south of the endposition
		if (startPosition == endPosition + Position(0, 1, 0) || startPosition == endPosition + Position(0, 2, 0) || startPosition == endPosition + Position(0, 3, 0))
		{
			return true;
		}
	}

	// same for the east-west oriented stairs.
	if (_save->getTile(endPosition + Position(1, 0, 0)) && _save->getTile(endPosition + Position(1, 0, 0))->getTerrainLevel() == -18)
	{
		if (_save->getTile(endPosition + Position(2, 0, 0)) && _save->getTile(endPosition + Position(2, 0, 0))->getTerrainLevel() != -12)
		{
			return false;
		}
		if (startPosition == endPosition + Position(1, 0, 0) || startPosition == endPosition + Position(2, 0, 0) || startPosition == endPosition + Position(3, 0, 0))
		{
			return true;
		}
	}
	return false;
}

/**
 * Checks, for the up/down button, if the movement is valid. Either there is a grav lift or the unit can fly and there are no obstructions.
 * @param bu Pointer to unit.
 * @param startPosition Unit starting position.
 * @param direction Up or Down
 * @return bool Whether it's valid.
 */
bool Pathfinding::validateUpDown(const BattleUnit *bu, const Position& startPosition, const int direction, bool missile) const
{
	Position endPosition;
	directionToVector(direction, &endPosition);
	endPosition += startPosition;
	Tile *startTile = _save->getTile(startPosition);
	Tile *destinationTile = _save->getTile(endPosition);

	if (!destinationTile)
	{
		return false;
	}

	if (startTile->hasGravLiftFloor() && destinationTile->hasGravLiftFloor())
	{
		if (missile)
		{
			if (direction == DIR_UP)
			{
				if (destinationTile->getMapData(O_FLOOR)->getLoftID(0) != 0)
					return false;
			}
			else if (startTile->getMapData(O_FLOOR)->getLoftID(0) != 0)
			{
				return false;
			}
		}
		return true;
	}
	else
	{
		// R2: the enemy's guided missile flies whatever its shooter walks on - its vertical step needs the open floor only
		if ((missile && AiProbe::r2Foe(bu)) || bu->getMovementType() == MT_FLY || startTile->hasLadder())
		{
			if ((direction == DIR_UP && destinationTile->hasNoFloor(_save)) // flying up only possible when there is no roof
				|| (direction == DIR_DOWN && startTile->hasNoFloor(_save)) // falling down only possible when there is no floor
				)
			{
				return true;
			}
		}
	}

	return false;
}

/**
 * Marks tiles for the path preview.
 * @param bRemove Remove preview?
 * @return True, if a path is previewed.
 */
bool Pathfinding::previewPath(bool bRemove)
{
	if (_path.empty() && !_teleportDestination)
		return false;

	if (!bRemove && _pathPreviewed)
		return false;

	_pathPreviewed = !bRemove;

	if (bRemove)
	{
		// use old values, player could unpress buttons.
	}
	else
	{
		_ctrlUsed = Options::strafe && _save->isCtrlPressed(true);
		_altUsed = Options::strafe && _save->isAltPressed(true);
	}

	if (!_path.empty())
		refreshPath();
	else
		refreshTeleportPreview();

	return true;
}

/**
 * Unmarks the tiles used for the path preview.
 * @return True, if the previewed path was removed.
 */
bool Pathfinding::removePreview()
{
	if (!_pathPreviewed)
		return false;
	previewPath(true);
	return true;
}

/**
 * Refresh the path preview.
 */
void Pathfinding::refreshPath()
{
	Position pos = _unit->getPosition();

	int tus = _unit->getTimeUnits();
	if (_unit->isKneeled())
	{
		tus -= _unit->getKneelUpCost();
	}
	int energy = _unit->getEnergy();
	int size = _unit->getArmor()->getSize() - 1;
	int total = _unit->isKneeled() ? _unit->getKneelUpCost() : 0;
	if (_unit->getArmor()->getTurnBeforeFirstStep())
	{
		int dir = getStartDirection();
		if (dir != -1 && dir != _unit->getDirection() && !reverseStart(_unit, dir))
		{
			int turnCost = std::abs(_unit->getDirection() - dir);
			if (turnCost > 4)
			{
				turnCost = 8 - turnCost;
			}
			turnCost = turnCost * _unit->getTurnCost();

			tus -= turnCost;
			total += turnCost;
		}
	}
	bool switchBack = false;
	if (_save->getBattleGame()->getReservedAction() == BA_NONE)
	{
		switchBack = true;
		_save->getBattleGame()->setTUReserved(BA_AUTOSHOT);
	}

	const bool running = _ctrlUsed && _unit->getArmor()->allowsRunning(_unit->isSmallUnit()) && (_path.size() > 1 || _altUsed);
	const bool strafing = !running && _ctrlUsed && _unit->getArmor()->allowsStrafing(_unit->isSmallUnit()) && _path.size() == 1;
	const bool sneaking = !running && _altUsed && _unit->getArmor()->allowsSneaking(_unit->isSmallUnit());

	const BattleActionMove bam = strafing ? BAM_STRAFE : running ? BAM_RUN : sneaking ? BAM_SNEAK : BAM_NORMAL;
	const MovementType movementType = getMovementType(_unit, nullptr, bam); //preview always for unit not missiles
	for (std::vector<int>::reverse_iterator i = _path.rbegin(); i != _path.rend(); ++i)
	{
		int dir = *i;
		PathfindingStep r = getTUCost(pos, dir, _unit, 0, bam);
		pos = r.pos;
		energy -= r.cost.energy;
		tus -= r.cost.time;
		total += r.cost.time;
		bool reserve = _save->getBattleGame()->checkReservedTU(_unit, total, _unit->getEnergy() - energy, true);
		for (int x = size; x >= 0; x--)
		{
			for (int y = size; y >= 0; y--)
			{
				Tile *tile = _save->getTile(pos + Position(x,y,0));
				Tile *tileAbove = _save->getTile(pos + Position(x,y,1));
				if (_pathPreviewed)
				{
					if (i == _path.rend() - 1)
					{
						tile->setPreview(10);
					}
					else
					{
						int nextDir = *(i + 1);
						tile->setPreview(nextDir);
					}
					// picture only (oxceHdPathStretch): how dear the step into this tile is, in twelfths of the usual one
					tile->setPreviewStep((dir < DIR_UP && r.cost.time > 0) ? r.cost.time * 12 / ((dir & 1) ? 6 : 4) : 0);
					if ((x && y) || size == 0)
					{
						tile->setTUMarker(std::max(0,tus));
						tile->setEnergyMarker(std::max(0,energy));
					}
					if (tileAbove && tileAbove->getPreview() == 0 && r.cost.time == 0 && movementType != MT_FLY) //unit fell down, retroactively make the tile above's direction marker to DOWN
					{
						tileAbove->setPreview(DIR_DOWN);
					}
				}
				else
				{
					tile->setPreview(-1);
					tile->setTUMarker(-1);
					tile->setEnergyMarker(-1);
				}
				tile->setMarkerColor(!_pathPreviewed ? 0 : ((tus>=0 && energy>=0)?(reserve?Pathfinding::green : Pathfinding::yellow) : Pathfinding::red));
			}
		}
	}
	if (switchBack)
	{
		_save->getBattleGame()->setTUReserved(BA_NONE);
	}
}

/**
 * Refresh the path preview.
 */
void Pathfinding::refreshTeleportPreview()
{
	if (!_teleportDestination)
	{
		Log(LOG_ERROR) << "No teleport destination for preview";
		return;
	}

	const MovementType movementType = getMovementType(_unit, nullptr, BAM_NORMAL);
	Tile* tile = _save->getTile(*_teleportDestination);
	Tile* tileAbove = _save->getTile(*_teleportDestination + Position(0, 0, 1));
	if (_pathPreviewed)
	{
		tile->setPreview(10);
		tile->setTUMarker(0);
		tile->setEnergyMarker(0);

		if (tileAbove && tileAbove->getPreview() == 0 && movementType != MT_FLY) // unit fell down, retroactively make the tile above's direction marker to DOWN
		{
			tileAbove->setPreview(DIR_DOWN);
		}

		tile->setMarkerColor(Pathfinding::green);
	}
	else
	{
		tile->setPreview(-1);
		tile->setTUMarker(-1);
		tile->setEnergyMarker(-1);
		tile->setMarkerColor(0);
	}
}

/**
 * Calculates the shortest path using Bresenham path algorithm.
 * @note This only works in the X/Y plane.
 * @param origin The position to start from.
 * @param target The position we want to reach.
 * @param missileTarget Target of the path.
 * @param sneak Is the unit sneaking?
 * @param maxTUCost Maximum time units the path can cost.
 * @return True if a path exists, false otherwise.
 */
bool Pathfinding::bresenhamPath(Position origin, Position target, BattleActionMove bam, const BattleUnit *missileTarget, bool sneak, int maxTUCost)
{
	int xd[8] = {0, 1, 1, 1, 0, -1, -1, -1};
	int yd[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

	int x, x0, x1, delta_x, step_x;
	int y, y0, y1, delta_y, step_y;
	int z, z0, z1, delta_z, step_z;
	int swap_xy, swap_xz;
	int drift_xy, drift_xz;
	int cx, cy, cz;
	Position lastPoint(origin);
	int dir;
	int lastTUCost = -1;
	Position nextPoint;
	_totalTUCost = {};

	//start and end points
	x0 = origin.x;	 x1 = target.x;
	y0 = origin.y;	 y1 = target.y;
	z0 = origin.z;	 z1 = target.z;

	//'steep' xy Line, make longest delta x plane
	swap_xy = abs(y1 - y0) > abs(x1 - x0);
	if (swap_xy)
	{
		std::swap(x0, y0);
		std::swap(x1, y1);
	}

	//do same for xz
	swap_xz = abs(z1 - z0) > abs(x1 - x0);
	if (swap_xz)
	{
		std::swap(x0, z0);
		std::swap(x1, z1);
	}

	//delta is Length in each plane
	delta_x = abs(x1 - x0);
	delta_y = abs(y1 - y0);
	delta_z = abs(z1 - z0);

	//drift controls when to step in 'shallow' planes
	//starting value keeps Line centred
	drift_xy  = (delta_x / 2);
	drift_xz  = (delta_x / 2);

	//direction of line
	step_x = 1;  if (x0 > x1) {  step_x = -1; }
	step_y = 1;  if (y0 > y1) {  step_y = -1; }
	step_z = 1;  if (z0 > z1) {  step_z = -1; }

	//starting point
	y = y0;
	z = z0;

	//step through longest delta (which we have swapped to x)
	for (x = x0; x != (x1+step_x); x += step_x)
	{
		//copy position
		cx = x;	cy = y;	cz = z;

		//unswap (in reverse)
		if (swap_xz) std::swap(cx, cz);
		if (swap_xy) std::swap(cx, cy);

		if (x != x0 || y != y0 || z != z0)
		{
			Position realNextPoint = Position(cx, cy, cz);
			// get direction
			for (dir = 0; dir < 8; ++dir)
			{
				if (xd[dir] == cx-lastPoint.x && yd[dir] == cy-lastPoint.y) break;
			}
			if (dir == 8)
			{
				if (cz-lastPoint.z > 0)
				{
					dir = DIR_UP;
				}
				else
				{
					dir = DIR_DOWN;
				}
			}
			PathfindingStep r = getTUCost(lastPoint, dir, _unit, missileTarget, bam);
			nextPoint = r.pos;
			int tuCost = r.cost.time + r.penalty.time;

			if (sneak && _save->getTile(nextPoint)->getVisible()) return false;

			// delete the following
			bool isDiagonal = (dir&1);
			int lastTUCostDiagonal = lastTUCost + lastTUCost / 2;
			int tuCostDiagonal = tuCost + tuCost / 2;
			if (nextPoint == realNextPoint && r.cost.time != INVALID_MOVE_COST && (tuCost == lastTUCost || (isDiagonal && tuCost == lastTUCostDiagonal) || (!isDiagonal && tuCostDiagonal == lastTUCost) || lastTUCost == -1)
				&& !isBlockedDirection(_unit, _save->getTile(lastPoint), dir, bam, missileTarget))
			{
				_path.push_back(dir);
			}
			else
			{
				return false;
			}
			if (missileTarget == 0 && r.cost.time != INVALID_MOVE_COST)
			{
				if (AiProbe::r2Foe(_unit) && !pathCostFits(_totalTUCost, r.cost, r.penalty))
				{
					return false; // R2: the sum would wrap round; the direct route is refused, A* answers
				}
				lastTUCost = tuCost;
				_totalTUCost = _totalTUCost + r.cost + r.penalty;
			}
			lastPoint = Position(cx, cy, cz);
		}
		//update progress in other planes
		drift_xy = drift_xy - delta_y;
		drift_xz = drift_xz - delta_z;

		//step in y plane
		if (drift_xy < 0)
		{
			y = y + step_y;
			drift_xy = drift_xy + delta_x;
		}

		//same in z
		if (drift_xz < 0)
		{
			z = z + step_z;
			drift_xz = drift_xz + delta_x;
		}
	}

	return true;
}

/**
 * Locates all tiles reachable to @a *unit with a TU cost no more than @a tuMax.
 * Uses Dijkstra's algorithm.
 * @param unit Pointer to the unit.
 * @param tuMax The maximum cost of the path to each tile.
 * @return An array of reachable tiles, sorted in ascending order of cost. The first tile is the start location.
 */
std::vector<int> Pathfinding::findReachable(const BattleUnit *unit, const BattleActionCost &cost)
{
	return findReachable(unit, cost, BAM_NORMAL);
}

/**
 * L3: findReachable with the steps costed in the given movement type (an AI escape by running); BAM_NORMAL - as before.
 */
std::vector<int> Pathfinding::findReachable(const BattleUnit *unit, const BattleActionCost &cost, BattleActionMove bam)
{
	// the pathfinding profile (OXCE_AI_PATHPROF, bench builds only): the ask, its answer's fingerprint and its time
	const bool asked = AiProbe::pathProf();
	const auto t0 = asked ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
	const void *site = asked ? __builtin_return_address(0) : nullptr;
	const Position start = unit->getPosition();
	const bool r2 = AiProbe::r2Foe(unit);
	int tuMax = unit->getTimeUnits() - cost.Time;
	int energyMax = unit->getEnergy() - cost.Energy;

	PathfindingCost costMax = { tuMax, energyMax };

	for (auto& pn : _nodes)
	{
		pn.reset();
	}
	PathfindingNode *startNode = getNode(start);
	startNode->connect({}, 0, 0);
	PathfindingOpenSet unvisited;
	unvisited.push(startNode);
	std::vector<PathfindingNode*> reachable;
	while (!unvisited.empty())
	{
		PathfindingNode *currentNode = unvisited.pop();
		Position const &currentPos = currentNode->getPosition();

		// Try all reachable neighbours.
		for (int direction = 0; direction < 10; direction++)
		{
			PathfindingStep r = getTUCost(currentPos, direction, unit, 0, bam);
			if (r.cost.time == INVALID_MOVE_COST) // Skip unreachable / blocked
				continue;
			if (r2 && !pathCostFits(currentNode->getTUCost(false), r.cost, r.penalty)) // R2: no wrap-around
			{
				continue;
			}
			PathfindingCost totalTuCost = currentNode->getTUCost(false) + r.cost + r.penalty;
			if (!(totalTuCost <= costMax)) // Run out of TUs/Energy
				continue;
			PathfindingNode *nextNode = getNode(r.pos);
			if (nextNode->isChecked()) // Our algorithm means this node is already at minimum cost.
				continue;
			// If this node is unvisited or visited from a better path.
			if (!nextNode->inOpenSet() || nextNode->getTUCost(false).time > totalTuCost.time)
			{
				nextNode->connect(totalTuCost, currentNode, direction);
				unvisited.push(nextNode);
			}
		}
		currentNode->setChecked();
		reachable.push_back(currentNode);
	}
	// a full order (time, energy, tile index); MinNodeCosts is not a strict weak order and std::sort with it
	// leaves the nodes in an order the standard does not define
	if (r2)
	{
		std::sort(reachable.begin(), reachable.end(), MinNodeCostsTotal());
	}
	else
	{
		std::sort(reachable.begin(), reachable.end(), MinNodeCosts());
	}
	std::vector<int> tiles;
	tiles.reserve(reachable.size());
	for (auto* pn : reachable)
	{
		tiles.push_back(_save->getTileIndex(pn->getPosition()));
	}
	if (asked)
	{
		// the answer is the tiles in their order with the cost to each (reachedTU reads it from the nodes)
		unsigned long long h = 1469598103934665603ULL;
		auto mix = [&h](long long v) { for (int i = 0; i < 8; ++i) h = (h ^ (unsigned long long)((v >> (i * 8)) & 0xff)) * 1099511628211ULL; };
		for (auto* pn : reachable)
		{
			mix(_save->getTileIndex(pn->getPosition()));
			mix(pn->getTUCost(false).time);
			mix(pn->getTUCost(false).energy);
		}
		const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
		AiProbe::pathAsk(2, 0, unit, start, start, (int)BAM_NORMAL, nullptr, tuMax, unit->getTimeUnits(), energyMax, h, (int)tiles.size(), tuMax, ns, site);
	}
	if (AiProbe::reachWanted(unit, cost))
	{
		// the decision record (OXCE_AI_RECORD_REUSE, bench builds only) takes this answer - the tiles in their order with the cost to
		// each, as reachedTU would read it - instead of asking the same once more before the unit thinks
		std::vector<std::pair<int, int>> got;
		got.reserve(reachable.size());
		for (auto* pn : reachable)
		{
			got.emplace_back(_save->getTileIndex(pn->getPosition()), pn->getTUCost(false).time);
		}
		AiProbe::reachTaken(_save, std::move(got));
	}
	return tiles;
}

/**
 * The cost of the path findReachable found to a tile; valid until the next pathfinding call.
 * @param pos The tile.
 * @return Time units spent to get there, or -1 if findReachable did not reach it.
 */
int Pathfinding::reachedTU(Position pos)
{
	PathfindingNode *node = getNode(pos);
	return node->isChecked() ? node->getTUCost(false).time : -1;
}

/**
 * Gets the strafe move setting.
 * @return Strafe move.
 */
bool Pathfinding::getStrafeMove() const
{
	return _strafeMove;
}

/**
 * Does the unit back up for a walk whose first step goes this way: straight behind it, its armor allows it, and the
 * player moves it (not the AI: an alien, a panicking unit or the bench's bot - their walks and their TU sums stay as they were).
 * @param unit The walking unit.
 * @param dir The first step's direction.
 * @return True, if the unit walks the path backwards with the hull facing the way it faced.
 */
bool Pathfinding::reverseStart(const BattleUnit *unit, int dir) const
{
	return dir >= 0 && dir < DIR_UP && dir == (unit->getDirection() + 4) % 8
		&& unit->getArmor()->allowsReverse()
		&& unit->getFaction() == FACTION_PLAYER
		&& _save->getBattleGame() && _save->getBattleGame()->getPanicHandled()
		&& !AiProbe::botTurn(_save);
}

/**
 * Gets the path preview setting.
 * @return True, if paths are previewed.
 */
bool Pathfinding::isPathPreviewed() const
{
	return _pathPreviewed;
}

/**
 * Sets _unit in order to abuse low-level pathfinding functions from outside the class.
 * @param unit Unit taking the path.
 */
void Pathfinding::setUnit(BattleUnit* unit)
{
	_unit = unit;
}

/**
 * Gets a reference to the current path.
 * @return the actual path.
 */
const std::vector<int> &Pathfinding::getPath() const
{
	return _path;
}

/**
 * Makes a copy of the current path.
 * @return a copy of the path.
 */
std::vector<int> Pathfinding::copyPath() const
{
	return _path;
}

#ifdef OXCE_AI_DEV
/**
 * PATROL_STUN_RESERVE_V2 (bench): keeps the first steps of the current path. The path is stored in reverse order
 * (dequeuePath takes the back), so the first steps are its last elements.
 * @param steps How many steps to keep; no more than the path has.
 * @param cost What the kept steps cost (becomes _totalTUCost).
 */
void Pathfinding::keepPathPrefix(size_t steps, PathfindingCost cost)
{
	if (steps >= _path.size())
	{
		return;
	}
	_path.erase(_path.begin(), _path.end() - steps);
	_totalTUCost = cost;
}

/**
 * The bench (plan V2, L0-B): TU of the cheapest path between two tiles, summed step by step as a walk spends them
 * (after A* _totalTUCost is the last node tried, not the path).
 * @return TU, or -1 if there is no path within maxTUCost.
 */
int Pathfinding::pathCost(BattleUnit *unit, Position from, Position to, BattleActionMove bam, int maxTUCost)
{
	_unit = unit;
	_path.clear();
	if (from == to)
	{
		return 0;
	}
	int sum = -1;
	if (aStarPath(from, to, bam, nullptr, false, maxTUCost))
	{
		sum = 0;
		Position p = from;
		for (auto it = _path.rbegin(); it != _path.rend(); ++it) // paths are stored in reverse order
		{
			PathfindingStep r = getTUCost(p, *it, unit, nullptr, bam);
			sum += r.cost.time;
			p = r.pos;
		}
	}
	_path.clear();
	return sum;
}
#endif

}
