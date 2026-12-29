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
#include "HdPresets.h"
#include <algorithm>
#include <cctype>
#include <utility>
#include "CrossPlatform.h"
#include "HdBattleHud.h"
#include "HdScreenThemes.h"
#include "HdUi.h"
#include "Logger.h"
#include "OptionInfo.h"
#include "Options.h"
#include "Yaml.h"

namespace OpenXcom
{

namespace HdPresets
{

namespace
{

const size_t MAX_NAME = 40;

/// What a set holds: the options of the look. The bounds are those of the HD menu's windows (OptionsHdState, the colour, the
/// buttons' look and letters). A bool option has lo = hi = -1 (the table does not bound it).
struct Key
{
	const char *id;
	int lo, hi;
};

/// The font's bound is the number of the font sets this machine has: see bound().
const int FONT_SETS = -2;

const Key KEYS[] = {
	{ "oxceHdUiSkin", 0, 3 },
	{ "oxceHdUiFont", 0, FONT_SETS },
	{ "oxceHdBattleHud", -1, -1 },
	{ "oxceHdBattleHudColor", 0, 9 },
	{ "oxceHdCustomKeyHue", 0, 359 }, { "oxceHdCustomKeySat", 0, 100 }, { "oxceHdCustomKeyVal", 0, 100 },
	{ "oxceHdCustomBackHue", 0, 359 }, { "oxceHdCustomBackSat", 0, 100 }, { "oxceHdCustomBackVal", 0, 100 },
	{ "oxceHdPanelHide", -1, -1 },
	{ "oxceHdWindowTheme", -1, -1 },
	{ "oxceHdWindowThemeColor", 0, 10 },
	{ "oxceHdWinKeyHue", 0, 359 }, { "oxceHdWinKeySat", 0, 100 }, { "oxceHdWinKeyVal", 0, 100 },
	{ "oxceHdButtonFace", 0, HdBattleHud::FACES - 1 },
	{ "oxceHdButtonShape", 0, HdBattleHud::SHAPES - 1 },
	{ "oxceHdButtonGloss", 0, 100 },
	{ "oxceHdButtonTextSize", 60, 100 },
	{ "oxceHdButtonInkHue", 0, 360 },
	{ "oxceHdButtonInkLight", 0, 100 },
	{ "oxceHdButtonInkTone", 0, 2 },
	{ "oxceHdButtonInkSat", 0, 100 },
};

const Key *findKey(const std::string &id)
{
	for (const Key &k : KEYS)
	{
		if (id == k.id) return &k;
	}
	return nullptr;
}

const OptionInfo *findOption(const std::string &id)
{
	for (const OptionInfo &info : Options::getOptionInfo())
	{
		if (info.id() == id) return &info;
	}
	return nullptr;
}

int bound(int hi)
{
	return hi == FONT_SETS ? HdUi::instance().fontSetCount() : hi;
}

std::string pathOf(const std::string &stem)
{
	return folder() + stem + ".yml";
}

}

std::string folder()
{
	return Options::getConfigFolder() + "hd_presets/";
}

std::string cleanName(const std::string &typed)
{
	std::string s = CrossPlatform::sanitizeFilename(typed);
	for (char &c : s)
	{
		if ((unsigned char)c < 32) c = '_';
	}
	// no spaces or dots at the ends (Windows drops them from a file's name)
	while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
	size_t from = 0;
	while (from < s.size() && (s[from] == ' ' || s[from] == '.')) ++from;
	s = s.substr(from);
	// at most MAX_NAME signs, without cutting a UTF-8 sign in two
	size_t signs = 0, bytes = 0;
	while (bytes < s.size())
	{
		if (((unsigned char)s[bytes] & 0xC0) != 0x80)
		{
			if (++signs > MAX_NAME) break;
		}
		++bytes;
	}
	s.resize(bytes);
	// the names Windows keeps for devices
	std::string up;
	for (char c : s) up += (char)std::toupper((unsigned char)c);
	for (const char *dev : { "CON", "PRN", "AUX", "NUL" })
	{
		if (up == dev) return "";
	}
	if (up.size() == 4 && (up.compare(0, 3, "COM") == 0 || up.compare(0, 3, "LPT") == 0) && up[3] >= '0' && up[3] <= '9')
	{
		return "";
	}
	return s;
}

std::vector<std::string> list()
{
	std::vector<std::string> names;
	for (const auto &f : CrossPlatform::getFolderContents(folder(), "yml"))
	{
		if (!std::get<1>(f))
		{
			names.push_back(CrossPlatform::noExt(std::get<0>(f)));
		}
	}
	std::sort(names.begin(), names.end());
	return names;
}

bool exists(const std::string &name)
{
	const std::string stem = cleanName(name);
	return !stem.empty() && CrossPlatform::fileExists(pathOf(stem));
}

Result save(const std::string &name)
{
	const std::string stem = cleanName(name);
	if (stem.empty())
	{
		return BAD_NAME;
	}
	std::string yaml;
	try
	{
		YAML::YamlRootNodeWriter writer;
		writer.setAsMap();
		writer.write("name", stem);
		auto options = writer["options"];
		options.setAsMap();
		for (const Key &k : KEYS)
		{
			const OptionInfo *info = findOption(k.id);
			if (info) info->save(options);
		}
		auto screens = writer["screens"];
		HdScreenThemes::instance().writeTo(screens);
		yaml = writer.emit().yaml;
	}
	catch (const std::exception &e)
	{
		Log(LOG_WARNING) << "HD presets: " << e.what();
		return WRITE_FAILED;
	}
	CrossPlatform::createFolder(folder());
	const std::string head = "# OXCE-HD: a set of the interface's look (HD menu, Windows and buttons, Sets of the look).\n";
	if (!CrossPlatform::writeFile(pathOf(stem), head + yaml + "\n"))
	{
		Log(LOG_WARNING) << "Failed to save " << pathOf(stem);
		return WRITE_FAILED;
	}
	return OK;
}

Result load(const std::string &name)
{
	const std::string stem = cleanName(name);
	if (stem.empty())
	{
		return BAD_NAME;
	}
	const std::string file = pathOf(stem);
	if (!CrossPlatform::fileExists(file))
	{
		return NOT_FOUND;
	}
	// Everything is read and checked first: a value out of bounds refuses the whole set, with the options as they were.
	std::vector<std::pair<const OptionInfo *, int>> values;
	try
	{
		YAML::YamlRootNodeReader reader(file);
		const YAML::YamlNodeReader options = reader["options"];
		const YAML::YamlNodeReader screens = reader["screens"];
		if (!options.isValid() || !options.isMap() || (screens.isValid() && !screens.isMap()))
		{
			return BAD_FILE;
		}
		for (const auto &item : options.children())
		{
			const std::string id(item.key());
			const Key *key = findKey(id);
			const OptionInfo *info = key ? findOption(id) : nullptr;
			if (!info)
			{
				Log(LOG_WARNING) << "HD presets: " << file << ": the key \"" << id << "\" is not one of a set's, skipped";
				continue;
			}
			int v;
			if (info->type() == OPTION_BOOL)
			{
				bool b;
				if (!item.tryReadVal(b)) return BAD_FILE;
				v = b ? 1 : 0;
			}
			else
			{
				if (!item.tryReadVal(v)) return BAD_FILE;
				if (v < key->lo || v > bound(key->hi))
				{
					Log(LOG_WARNING) << "HD presets: " << file << ": " << id << " = " << v << " is out of bounds, the set is not put in";
					return OUT_OF_RANGE;
				}
			}
			values.emplace_back(info, v);
		}
		// the themes by screen: into the file at once, and read again from it as the game does (a screen with no theme in the set
		// has none after it)
		if (!HdScreenThemes::instance().readFrom(screens))
		{
			return BAD_FILE;
		}
	}
	catch (const std::exception &e)
	{
		Log(LOG_WARNING) << "HD presets: " << file << " is not read: " << e.what();
		return BAD_FILE;
	}
	if (!HdScreenThemes::instance().save())
	{
		HdScreenThemes::instance().load();
		return WRITE_FAILED;
	}
	HdScreenThemes::instance().load();
	const int font = Options::oxceHdUiFont;
	for (const auto &v : values)
	{
		if (v.first->type() == OPTION_BOOL) *v.first->asBool() = v.second != 0;
		else *v.first->asInt() = v.second;
	}
	if (Options::oxceHdUiFont != font)
	{
		HdUi::instance().applyFontOption();   // as the menu's own row does: the list is drawn with the face that was picked
	}
	return OK;
}

bool remove(const std::string &name)
{
	const std::string stem = cleanName(name);
	return !stem.empty() && CrossPlatform::deleteFile(pathOf(stem));
}

}

}
