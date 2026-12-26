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
#include "Position.h"
#include <functional>

namespace OpenXcom
{

class PathfindingOpenSet;
struct OpenSetEntry;

/**
 * Cost of one step.
 * As this is 2d point value it is not totally ordered.
 */
struct PathfindingCost
{
	Sint16 time = 0;
	Sint16 energy = 0;

	/// Default constructor.
	PathfindingCost() = default;

	/// Constructor from ints.
	PathfindingCost(int t, int e) : time(t), energy(e) {}

	PathfindingCost operator+(PathfindingCost c) const
	{
		return {
			static_cast<Sint16>(time + c.time),
			static_cast<Sint16>(energy + c.energy),
		};
	}

	bool operator<=(PathfindingCost c) const
	{
		return time <= c.time && energy <= c.energy;
	}
	bool operator>=(PathfindingCost c) const
	{
		return time >= c.time && energy >= c.energy;
	}
	bool operator<(PathfindingCost c) const
	{
		return time < c.time && energy < c.energy;
	}
	bool operator>(PathfindingCost c) const
	{
		return time > c.time && energy > c.energy;
	}
};

/**
 * Result of one step in pathfinding algorithm.
 */
struct PathfindingStep
{
	/// Real cost of moving one step.
	PathfindingCost cost;
	/// Pathfinding penalty for given step.
	PathfindingCost penalty = { };
	/// Final position of one step.
	Position pos = { };
};

/**
 * A class that holds pathfinding info for a certain node on the map.
 */
class PathfindingNode
{
private:
	Position _pos;
	PathfindingCost _tuCost;
	PathfindingNode* _prevNode;
	int _prevDir;
	/// Approximate cost to reach goal position.
	Sint16 _tuGuess;
	/// Is best path find for this tile.
	bool _checked;
	// Invasive field needed by PathfindingOpenSet
	Uint8 _openentry;
	friend class PathfindingOpenSet;
public:
	/// Creates a new PathfindingNode class.
	PathfindingNode(Position pos);
	/// Cleans up the PathfindingNode.
	~PathfindingNode();
	/// Gets the node position.
	Position getPosition() const;
	/// Resets the node.
	void reset();
	/// Is checked?
	bool isChecked() const;
	/// Marks the node as checked.
	void setChecked() { _checked = true; }
	/// Gets the TU cost.
	PathfindingCost getTUCost(bool missile) const { return missile ? PathfindingCost{} : _tuCost; }
	/// Gets the previous node.
	PathfindingNode* getPrevNode() const;
	/// Gets the previous walking direction.
	int getPrevDir() const;
	/// Is this node already in a PathfindingOpenSet?
	bool inOpenSet() const { return (_openentry != 0); }
	/// Gets the approximate cost to reach the target position.
	int getTUGuess() const { return _tuGuess; }

	#ifdef __MORPHOS__
	#undef connect
	#endif

	/// Connects to previous node along the path.
	void connect(PathfindingCost cost, PathfindingNode* prevNode, int prevDir, Position target);
	/// Connects to previous node along a visit.
	void connect(PathfindingCost cost, PathfindingNode* prevNode, int prevDir);
};

/**
 * Compares PathfindingNode pointers based on TU cost.
 */
class MinNodeCosts
{
public:
	/**
	 * Compares nodes @a *a and @a *b.
	 * @param a Pointer to first node.
	 * @param b Pointer to second node.
	 * @return True if node @a *a must come before @a *b.
	 */
	bool operator()(const PathfindingNode *a, const PathfindingNode *b) const
	{
		return a->getTUCost(false) < b->getTUCost(false);
	}
};

/**
 * A strict weak order for sorting the reachable nodes - time, then energy, then the node's place in the
 * node array (the tile index). MinNodeCosts above compares both components at once and is not one.
 */
class MinNodeCostsTotal
{
public:
	bool operator()(const PathfindingNode *a, const PathfindingNode *b) const
	{
		const PathfindingCost ca = a->getTUCost(false), cb = b->getTUCost(false);
		if (ca.time != cb.time) return ca.time < cb.time;
		if (ca.energy != cb.energy) return ca.energy < cb.energy;
		return std::less<const PathfindingNode*>()(a, b);
	}
};

/// Does the sum of the three costs fit the 16-bit fields, counted before it is narrowed?
inline bool pathCostFits(PathfindingCost a, PathfindingCost b, PathfindingCost c)
{
	return (int)a.time + b.time + c.time <= 32767 && (int)a.energy + b.energy + c.energy <= 32767;
}

}
