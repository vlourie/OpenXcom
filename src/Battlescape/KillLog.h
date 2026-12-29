#pragma once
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
#include "../Engine/Surface.h"
#include "../Engine/Unicode.h"
#include <deque>
#include <memory>
#include <set>
#include <string>

namespace OpenXcom
{
class Game;
class BattleUnit;
enum class DeathCause;
struct Element;

// Optional battlescape overlay configured by the killLog interface rule.
class KillLog
{
public:
	KillLog(Game *game, const Element &style);
	void record(const BattleUnit *attacker, const BattleUnit &victim, const std::string &weapon, bool stunned);
	void blit(SDL_Surface *screen, const SDL_Color *palette, int right);

private:
	struct Name
	{
		std::string text;
		int color = 0;
		UString hdText;
		int x = 0, width = 0;
	};
	struct Row
	{
		Name attacker, victim;
		std::string weapon;
		bool stunned;
		DeathCause cause;
		std::unique_ptr<Surface> image;
		int screenWidth = 0, scale = 0;
		bool hdFont = false;
		Uint32 born = 0;
	};
	Game *_game;
	const Element &_style;
	std::deque<Row> _rows;
	std::set<int> _reportedDeaths;
	int nameColor(const BattleUnit *unit) const;
	void renderRow(Row &row, int width, const SDL_Color *palette);
};
}
