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
#include <string>
#include <vector>

namespace OpenXcom
{

/**
 * The player's own sets of the HD interface's look (XP-000585): the battle panel, the windows' colour and buttons, the skin,
 * the font and the themes by screen, kept apart as <config folder>/hd_presets/<name>.yml and put back on a click. The file has the
 * name, the options (only those in the table of HdPresets.cpp: never the scale, the mode, the keys or the machine's settings)
 * and the screens (a copy of hd_screen_themes.yml). Only the picture is in a set: no rule of the game.
 */
namespace HdPresets
{

enum Result
{
	OK,
	BAD_NAME,        ///< the name is empty or cannot be a file's
	NOT_FOUND,       ///< no such set
	BAD_FILE,        ///< the file is not a set
	OUT_OF_RANGE,    ///< a value in the file is outside what the option takes: nothing was put
	WRITE_FAILED
};

/// The folder of the sets, with the slash at the end.
std::string folder();
/// The file's name a typed name makes (trimmed, unfit signs replaced); empty if there is none.
std::string cleanName(const std::string &typed);
/// The names of the sets, in order.
std::vector<std::string> list();
bool exists(const std::string &name);
/// Writes the set of the options and the themes as they are now.
Result save(const std::string &name);
/// Puts the set in: the options in memory (the HD menu's OK keeps them), the themes by screen into hd_screen_themes.yml at once.
/// A value out of bounds is a refusal of the whole set; a key that is not in the table is skipped with a line in the log.
Result load(const std::string &name);
bool remove(const std::string &name);

}

}
