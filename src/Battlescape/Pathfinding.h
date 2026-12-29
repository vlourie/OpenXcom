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
#include <algorithm>
#include <vector>
#include <optional>
#include "Position.h"
#include "PathfindingNode.h"
#include "../Mod/MapData.h"

namespace OpenXcom
{

class SavedBattleGame;
class Tile;
class BattleUnit;
struct BattleActionCost;

enum BattleActionMove : char;


/**
 * A utility class that calculates the shortest path between two points on the battlescape map.
 */
class Pathfinding
{
private:
	constexpr static int dir_max = 10;
	constexpr static int dir_x[dir_max] = {  0, +1, +1, +1,  0, -1, -1, -1,  0,  0};
	constexpr static int dir_y[dir_max] = { -1, -1,  0, +1, +1, +1,  0, -1,  0,  0};
	constexpr static int dir_z[dir_max] = {  0,  0,  0,  0,  0,  0,  0,  0, +1, -1};

	SavedBattleGame *_save;
	std::vector<PathfindingNode> _nodes;
	int _size;
	BattleUnit *_unit;
	bool _pathPreviewed;
	bool _strafeMove;
	bool _atDestination = false;
	bool _ctrlUsed = false;
	bool _altUsed = false;
	PathfindingCost _totalTUCost;

	/// Gets the node at certain position.
	PathfindingNode *getNode(Position pos);

	/// Gets movement type of unit or movement of missile.
	MovementType getMovementType(const BattleUnit *unit, const BattleUnit *missileTarget, BattleActionMove bam) const;
	/// Determines whether a tile blocks a certain movementType.
	bool isBlocked(const BattleUnit *unit, const Tile *tile, const int part, BattleActionMove bam, const BattleUnit *missileTarget, int bigWallExclusion = -1) const;
	/// Determines whether or not movement between start tile and end tile is possible in the direction.
	bool isBlockedDirection(const BattleUnit *unit, const Tile *startTile, const int direction, BattleActionMove bam, const BattleUnit *missileTarget) const;
	/// Tries to find a straight line path between two positions.
	bool bresenhamPath(Position origin, Position target, BattleActionMove bam, const BattleUnit *missileTarget, bool sneak = false, int maxTUCost = 1000);
	/// Tries to find a path between two positions.
	bool aStarPath(Position origin, Position target, BattleActionMove bam, const BattleUnit *missileTarget, bool sneak = false, int maxTUCost = 1000);
	/// Determines whether a unit can fall down from this tile.
	bool canFallDown(const Tile *destinationTile) const;
	/// Determines whether a unit can fall down from this tile.
	bool canFallDown(const Tile *destinationTile, int size) const;
	/// Calculates final destination of path if possible
	std::optional<Position> tryCalculateFinalPosition(Position endPosition, const BattleUnit* unit, BattleActionMove bam, const BattleUnit* missileTarget);

	std::vector<int> _path;
	std::optional<Position> _teleportDestination;
	/// nodes the last calculate's A* took off its open list (0 after a straight path or no search): what the search cost, for the bench
	int _expanded = 0;
	/// The cap the last A* ran under (closedTiles).
	int _searchCap = 0;
	/// R2 enemy's ambush (componentTiles): the nodes the last A* turned away for their cost (the cap, the no-wrap check) while they
	/// were in no list, and whether it banned a first step.
	std::vector<const PathfindingNode*> _costRefused;
	bool _refusedFirst = false;
	/// REPEATED_BLOCKED_STEP_V1 (bench, AiProbe::blockedStepPlan): first steps calculate() must not take; empty but there
	std::vector<int> _bannedFirst;
	bool bannedFirst(int dir) const { return std::find(_bannedFirst.begin(), _bannedFirst.end(), dir) != _bannedFirst.end(); }
	/// KNOWN_OCCUPANT_PATH_V1 (bench, AIModule::think): the unit whose paths take the occupant's tiles as blocked, and how
	/// many times isBlocked did so since the hits were last taken
	const BattleUnit *_knownOccupantFor = nullptr, *_knownOccupant = nullptr;
	mutable int _knownOccupantHits = 0;
	/// PATROL_NO_PATH_CAUSE (bench, probeReach only): the kinds of units isBlocked lets through (IGNORE_*); 0 outside it
	int _probeIgnore = 0;
	/// OXCE-HD (armor crushTerrain): getTUCost is asking for a unit that drives through walls and objects; outside it - never
	mutable bool _crushOn = false;
	/// The parts the last getTUCost step breaks, each once.
	mutable std::vector<std::pair<Position, TilePart>> _crushStep;
	/// Does the step break this part (it would block)? Notes it in _crushStep if so.
	bool crushes(const BattleUnit *unit, const Tile *tile, TilePart part) const;
	/// The part's move cost: 0 for a part the step breaks.
	int partCost(const BattleUnit *unit, const Tile *tile, TilePart part, MovementType movementType) const;

  public:
	/// PATROL_NO_PATH_CAUSE (bench): units probeReach may let through - the unit's own side; the others isBlocked stops it at
	/// because it knows of them (player: visible; hostile: spotted by this unit this turn; the known occupant); any unit at all,
	/// whatever the unit knows (also the big-unit and falling rules)
	enum { IGNORE_OWN = 1, IGNORE_SEEN = 2, IGNORE_ALL_UNITS = 4 };
	/// PATROL_NO_PATH_CAUSE (bench, passive): would calculate(unit, to, BAM_NORMAL) find a path with those units not blocking?
	/// 1 a path, 0 none, -1 refused before searching; expanded gets the nodes its A* closed.
	int probeReach(BattleUnit *unit, Position to, int ignore, int &expanded);
	/// STALE_REACH_SHADOW (bench, passive): does a path for calculate(unit, to, BAM_NORMAL) exist - asked by a search of its own
	/// that touches none of calculate's state. 1 found (cost gets it), 0 none (the reachable part exhausted, the cap dropped
	/// nothing left unreached), 2 undecided (exhausted, the cap dropped a tile never reached; or found too near the cap for
	/// calculate's A* to be sure of it), 3 not asked (the unit stands on
	/// the destination), -1 refused before searching.
	int witnessReach(BattleUnit *unit, Position to, int weight, int &expanded, int &cost);
	/// EXACT_STALE_REACH_V1 (bench): leave the state calculate(unit, ..., BAM_NORMAL) and abortPath() would, when witnessReach
	/// answered in their place.
	void settleWitness(BattleUnit *unit);
	/// Where calculate(unit, endPosition, bam) would search to, or none if it refuses before searching (AMBUSH_NEGATIVE_MEMO_V2).
	std::optional<Position> finalPositionFor(BattleUnit *unit, Position endPosition, BattleActionMove bam);
	/// Determines whether the unit is going up a stairs.
	bool isOnStairs(Position startPosition, Position endPosition) const;
	/// Determines whether or not movement between start tile and end tile is possible in the direction.
	bool isBlockedDirection(const BattleUnit *unit, Tile *startTile, const int direction) const;

	/// Default move cost for tile that have floor with 0 cost.
	static constexpr int DEFAULT_MOVE_COST = 4;
	/// Default move cost for changing level for fly or gravlift.
	static constexpr int DEFAULT_MOVE_FLY_COST = 8;
	/// How much time units one move can have.
	static constexpr int MAX_MOVE_COST = 100;
	/// Fake cost representing invalid move.
	static constexpr int INVALID_MOVE_COST = 255;
	/// Fire penalty used in path search.
	static constexpr int FIRE_PREVIEW_MOVE_COST = 32;

	static const int DIR_UP = 8;
	static const int DIR_DOWN = 9;
	enum bigWallTypes
	{
		/**
		     /###\
		 W  /#####\  N
		   /#######\
		  |#########|
		   \#######/
		 S  \#####/  E
		     \###/
		 */
		BLOCK = 1,

		/**
		     /   \
		 W  /     \  N
		   /#######\
		  |#########|
		   \#######/
		 S  \     /  E
		     \   /
		 */
		BIGWALLNESW = 2,

		/**
		     /###\
		 W  / ### \  N
		   /  ###  \
		  |   ###   |
		   \  ###  /
		 S  \ ### /  E
		     \###/
		 */
		BIGWALLNWSE = 3,

		/**
		     /## \
		 W  /##   \  N
		   /##     \
		  |##       |
		   \       /
		 S  \     /  E
		     \   /
		 */
		BIGWALLWEST = 4,

		/**
		     / ##\
		 W  /   ##\  N
		   /     ##\
		  |       ##|
		   \       /
		 S  \     /  E
		     \   /
		 */
		BIGWALLNORTH = 5,

		/**
		     /   \
		 W  /     \  N
		   /       \
		  |       ##|
		   \     ##/
		 S  \   ##/  E
		     \ ##/
		 */
		BIGWALLEAST = 6,

		/**
		     /   \
		 W  /     \  N
		   /       \
		  |##       |
		   \##     /
		 S  \##   /  E
		     \## /
		 */
		BIGWALLSOUTH = 7,

		/**
		     /   \
		 W  /     \  N
		   /       \
		  |##     ##|
		   \##   ##/
		 S  \#####/  E
		     \###/
		 */
		BIGWALLEASTANDSOUTH = 8,

		/**
		     /###\
		 W  /#####\  N
		   /##   ##\
		  |##     ##|
		   \       /
		 S  \     /  E
		     \   /
		 */
		BIGWALLWESTANDNORTH = 9,
	};
	static const int O_BIGWALL = -1;
	static int red;
	static int green;
	static int yellow;

	/// Creates a new Pathfinding class.
	Pathfinding(SavedBattleGame *save);
	/// Cleans up the Pathfinding.
	~Pathfinding();
	/// Calculates the shortest path.
	void calculate(BattleUnit *unit, Position endPosition, BattleActionMove bam, const BattleUnit *missileTarget = 0, int maxTUCost = 1000);

	/// Calculates teleport destination.
	void calculateTeleportDestination(BattleUnit* unit, Position endPosition, BattleActionMove bam);
	/// Get teleport destination
	std::optional<Position> getTeleportDestination() const noexcept;

	/**
	 * Converts direction to a vector. Direction starts north = 0 and goes clockwise.
	 * @param direction Source direction.
	 * @param vector Pointer to a position (which acts as a vector).
	 */
	constexpr static void directionToVector(int direction, Position *vector)
	{
		vector->x = dir_x[direction];
		vector->y = dir_y[direction];
		vector->z = dir_z[direction];
	}

	/**
	 * Converts direction to a vector. Direction starts north = 0 and goes clockwise.
	 * @param vector Pointer to a position (which acts as a vector).
	 * @param dir Resulting direction.
	 */
	constexpr static void vectorToDirection(Position vector, int &dir)
	{
		dir = vectorToDirection(vector);
	}

	/**
	 * Converts direction to a vector. Direction starts north = 0 and goes clockwise.
	 * @param vector Pointer to a position (which acts as a vector).
	 * @return dir Resulting direction.
	 */
	constexpr static int vectorToDirection(Position vector)
	{
		for (int i = 0; i < 8; ++i)
		{
			if (dir_x[i] == vector.x && dir_y[i] == vector.y)
			{
				return i;
			}
		}
		return -1;
	}

	/// Checks whether a path is ready and gives the first direction.
	int getStartDirection() const;
	/// The last calculate() was asked for the tile the unit stands on (an empty path that
	/// is not a refusal).
	bool atDestination() const;
	/// Dequeues a direction.
	int dequeuePath();
	/// Gets the TU cost to move from 1 tile to the other.
	PathfindingStep getTUCost(Position startPosition, int direction, const BattleUnit *unit, const BattleUnit *missileTarget, BattleActionMove bam) const;
	/// Aborts the current path.
	void abortPath();
	/// Gets the strafe move setting.
	bool getStrafeMove() const;
	/// Does the unit back up for a walk whose first step goes this way (straight behind it, armor allowsReverse, the player's own move)?
	bool reverseStart(const BattleUnit *unit, int dir) const;
	/// Can this unit break the part by driving through it (armor crushTerrain, the player's own move; not a door, an objective,
	/// a base module, an explosive, a grav lift or a floor)?
	bool canCrush(const BattleUnit *unit, const Tile *tile, TilePart part) const;
	/// The parts the last getTUCost step breaks (empty for every unit without crushTerrain).
	const std::vector<std::pair<Position, TilePart>> &getCrushStep() const { return _crushStep; }
	/// Checks, for the up/down button, if the movement is valid.
	bool validateUpDown(const BattleUnit *bu, const Position& startPosition, const int direction, bool missile = false) const;

	/// Previews the path.
	bool previewPath(bool bRemove = false);
	/// Removes the path preview.
	bool removePreview();
	/// Refresh the path preview.
	void refreshPath();
	/// Refresh the teleport preview.
	void refreshTeleportPreview();

	/// Sets _unit in order to abuse low-level pathfinding functions from outside the class.
	void setUnit(BattleUnit *unit);
	/// Gets all reachable tiles, based on cost.
	std::vector<int> findReachable(const BattleUnit *unit, const BattleActionCost &cost);
	/// L3: the same in the given movement type (BAM_RUN for a running escape).
	std::vector<int> findReachable(const BattleUnit *unit, const BattleActionCost &cost, BattleActionMove bam);
	/// The time units the last findReachable spent to get to pos, or -1 if it did not get there.
	int reachedTU(Position pos);
	/// Gets _totalTUCost; finds out whether we can hike somewhere in this turn or not.
	int getTotalTUCost() const { return _totalTUCost.time; }
	/// Nodes the last calculate's A* expanded; 0 when the straight path did or nothing was searched.
	int getExpanded() const { return _expanded; }
	/// AMBUSH_NEGATIVE_MEMO_V1 (bench, AIModule::setupAmbush): the tiles the last calculate() closed when its A* ran out of open
	/// nodes - every tile the unit can reach from where it stands under that search's costs; empty unless the last search failed
	/// that way with every closed tile under half its cap. Read only; the next search overwrites the flags it reads.
	std::vector<char> closedTiles() const;
	/// R2 enemy's ambush: the tiles the last calculate() closed when its A* ran out of open nodes, banned no first step and closed
	/// later every node it had turned away for its cost - then they are all the unit can reach from where it stands by the steps
	/// getTUCost allows, whatever the order or the cap; empty otherwise. Read only.
	std::vector<char> componentTiles() const;
	/// REPEATED_BLOCKED_STEP_V1 (bench): the first steps the next calculate() calls must not take; empty clears.
	void setBannedFirst(const std::vector<int> &dirs) { _bannedFirst = dirs; }
	/// KNOWN_OCCUPANT_PATH_V1 (bench): the tiles of occupant are blocked for unit's paths (not for missiles) until the next
	/// call; null clears. Other units' paths are not touched.
	void setKnownOccupant(const BattleUnit *unit, const BattleUnit *occupant) { _knownOccupantFor = unit; _knownOccupant = occupant; }
	/// KNOWN_OCCUPANT_PATH_V1: the occupant set for unit's paths, or null.
	const BattleUnit *getKnownOccupant(const BattleUnit *unit) const { return unit && unit == _knownOccupantFor ? _knownOccupant : nullptr; }
	/// KNOWN_OCCUPANT_PATH_V1: how many times isBlocked blocked the occupant's tile since the last take; starts the count again.
	int takeKnownOccupantHits() { const int n = _knownOccupantHits; _knownOccupantHits = 0; return n; }
	/// Gets the path preview setting.
	bool isPathPreviewed() const;
	/// Gets the modifier setting.
	bool isModifierCtrlUsed() const { return _ctrlUsed; }
	/// Gets the modifier setting.
	bool isModifierAltUsed() const { return _altUsed; }
	/// Gets a reference to the path.
	const std::vector<int> &getPath() const;
	/// Makes a copy to the path.
	std::vector<int> copyPath() const;
#ifdef OXCE_AI_DEV
	/// The bench (plan V2, L0-B): TU of the cheapest path between two tiles for this unit, -1 if there is none. Uses this
	/// object's nodes and path: call it on a Pathfinding of its own, never on the battle's.
	int pathCost(BattleUnit *unit, Position from, Position to, BattleActionMove bam, int maxTUCost = 1000);
	/// PATROL_STUN_RESERVE_V2 (bench): keeps only the first `steps` steps of the current path (the rest of it is dropped,
	/// nothing searched again); cost is what those steps cost.
	void keepPathPrefix(size_t steps, PathfindingCost cost);
#endif
};

}
