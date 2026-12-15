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
#include "KillLog.h"
#include "../Engine/Game.h"
#include "../Engine/HdItems.h"
#include "../Engine/HdUi.h"
#include "../Engine/HdWorkers.h"
#include "../Engine/SurfaceSet.h"
#include "../Interface/Text.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/RuleItem.h"
#include "../Savegame/BattleUnit.h"
#include <algorithm>
#include <cmath>
#include <climits>

namespace OpenXcom
{
namespace
{
constexpr float nameHeight = 6.0f;

// Index zero is transparent on the tactical map.
Uint8 paletteIndex(const SDL_Color *palette, int rgb)
{
	int best = 1, distance = INT_MAX;
	for (int i = 1; i < 256; ++i)
	{
		int r = palette[i].r - ((rgb >> 16) & 255);
		int g = palette[i].g - ((rgb >> 8) & 255);
		int b = palette[i].b - (rgb & 255);
		int d = 2*r*r + 3*g*g + b*b;
		if (d < distance) { best = i; distance = d; }
	}
	return (Uint8)best;
}

void paintName(Surface &row, Text &text, int x, int width, const SDL_Color *palette, int rgb)
{
	// Preserve the font's highlights and outline. A flat mask fills the counters in small glyphs.
	Uint8 shades[6] = {};
	for (int i = 1; i <= 5; ++i)
	{
		int brightness = 100 - (i-1)*23;
		int r = ((rgb >> 16) & 255)*brightness/100;
		int g = ((rgb >> 8) & 255)*brightness/100;
		int b = (rgb & 255)*brightness/100;
		shades[i] = paletteIndex(palette, (r << 16) | (g << 8) | b);
	}
	text.draw();
	for (int y = 0; y < text.getHeight(); ++y)
		for (int col = 0; col < width; ++col)
			if (Uint8 shade = text.getPixel(col, y))
				row.setPixel(x + col, 1 + y, shades[std::min<int>(5, shade)]);
}

void paintStun(Surface &row, int center, Uint8 color)
{
	// Two stepped Z shapes stay readable even at the smallest battlescape scale.
	const int y = row.getHeight()/2;
	for (int i = 0; i < 2; ++i)
	{
		int x = center - 6 + 8*i, top = y - 1 - 2*i, size = 5-i;
		row.drawLine(x, top, x+size, top, color);
		row.drawLine(x+size, top, x, top+size, color);
		row.drawLine(x, top+size, x+size, top+size, color);
	}
}

// Use the inventory's item-specific HD picture and weather palette when available.
// The rotated thumbnail lives with the row, so no resampling happens on subsequent frames.
bool attachHdIcon(Surface &row, const RuleItem *item, const SurfaceSet *set, int x, int room, int k)
{
	HdItems::Pick pick;
	if (!HdItems::pick(item, nullptr, nullptr, 0, item->getBigSprite(), set, HdItems::GRID, k, pick, row.getPalette())
		&& !HdItems::pick(item, nullptr, nullptr, 0, item->getBigSprite(), set, HdItems::HAND, k, pick, row.getPalette()))
	{
		return false;
	}
	const auto &src = *pick.frame;
	const int x0 = std::max(0, (pick.clipX - pick.dx) * k);
	const int x1 = std::min(src.width, (pick.clipX - pick.dx + pick.clipW) * k);
	const int y0 = std::max(0, (pick.clipY - pick.dy) * k);
	const int y1 = std::min(src.height, (pick.clipY - pick.dy + pick.clipH) * k);
	int left = x1, right = x0, top = y1, bottom = y0;
	for (int sy = y0; sy < y1; ++sy)
	{
		const int begin = std::max<int>(src.rows[sy].begin, x0);
		const int end = std::min<int>(src.rows[sy].end, x1);
		if (begin >= end) continue;
		top = std::min(top, sy);
		bottom = sy + 1;
		left = std::min(left, begin);
		right = std::max(right, end);
	}
	if (right <= left || bottom <= top) return false;

	HdFrame rotated;
	rotated.width = bottom - top;
	rotated.height = right - left;
	rotated.pixels.resize(rotated.width * rotated.height);
	if (!HdWorkers::instance().run(rotated.height, [&](int dy)
	{
		for (int dx = 0; dx < rotated.width; ++dx)
			rotated.pixels[dy * rotated.width + dx] = src.row(bottom - 1 - dx)[left + dy];
	})) return false;

	const double scale = std::min(double(room) / rotated.width, double(row.getHeight() - 2) / rotated.height);
	HdItems::Pick icon;
	icon.clipW = std::max(1, (int)std::lround(rotated.width * scale));
	icon.clipH = std::max(1, (int)std::lround(rotated.height * scale));
	auto fitted = std::make_shared<HdFrame>();
	HdSprites::resample(rotated, icon.clipW * k, icon.clipH * k, *fitted);
	icon.frame = fitted;
	HdItems::attach(&row, icon, x + (room - icon.clipW) / 2, (row.getHeight() - icon.clipH) / 2);
	return true;
}

void paintIcon(Surface &row, const Surface *sprite, int x, int room, Uint8 fallbackColor)
{
	int left = sprite ? sprite->getWidth() : 0, top = sprite ? sprite->getHeight() : 0;
	int right = -1, bottom = -1;
	if (sprite)
	{
		for (int sy = 0; sy < sprite->getHeight(); ++sy)
			for (int sx = 0; sx < sprite->getWidth(); ++sx)
				if (sprite->getPixel(sx, sy))
				{
					left = std::min(left, sx); right = std::max(right, sx);
					top = std::min(top, sy); bottom = std::max(bottom, sy);
				}
	}
	const int cy = row.getHeight() / 2;
	if (right < left)
	{
		// Death without an item sprite (fire, terrain or an innate attack).
		const int cx = x + room / 2;
		row.drawLine(cx-3, cy-3, cx+3, cy+3, fallbackColor);
		row.drawLine(cx-3, cy+3, cx+3, cy-3, fallbackColor);
		return;
	}
	const int sw = right-left+1, sh = bottom-top+1;
	// The source top-left pixel becomes the top-right pixel in the rotated icon.
	const int iw = sh, ih = sw;
	const double scale = std::min((double)room/iw, (double)(row.getHeight()-2)/ih);
	const int w = std::max(1, (int)std::lround(iw*scale)), h = std::max(1, (int)std::lround(ih*scale));
	const int originX = x + (room - w) / 2, originY = (row.getHeight() - h) / 2;
	// Pick the closest opaque texel in each footprint so thin barrels survive downscaling.
	for (int dy = 0; dy < h; ++dy)
	{
		const int v0 = dy * ih / h, v1 = std::max(v0 + 1, (dy + 1) * ih / h);
		for (int dx = 0; dx < w; ++dx)
		{
			const int u0 = dx * iw / w, u1 = std::max(u0 + 1, (dx + 1) * iw / w);
			int bestDistance = INT_MAX;
			Uint8 ink = 0;
			for (int v = v0; v < v1; ++v)
				for (int u = u0; u < u1; ++u)
				{
					const Uint8 pixel = sprite->getPixel(left + v, bottom - u);
					const int du = 2*u - (u0 + u1 - 1), dv = 2*v - (v0 + v1 - 1);
					const int distance = du*du + dv*dv;
					if (pixel && distance < bestDistance)
					{
						bestDistance = distance;
						ink = pixel;
					}
				}
			if (ink) row.setPixel(originX + dx, originY + dy, ink);
		}
	}
}
}

KillLog::KillLog(Game *game, const Element &style) : _game(game), _style(style) {}

int KillLog::nameColor(const BattleUnit *unit) const
{
	switch (unit->getFaction())
	{
	case FACTION_PLAYER: return _style.color;
	case FACTION_HOSTILE: return _style.color2;
	default: return _style.border;
	}
}

void KillLog::record(const BattleUnit *attacker, const BattleUnit &victim, const std::string &weapon, bool stunned)
{
	// The game can check casualties again before a fall finishes. A revived unit can be stunned again.
	if (stunned && victim.getStatus() == STATUS_COLLAPSING) return;
	if (!stunned && !_reportedDeaths.insert(victim.getId()).second) return;
	auto *lang = _game->getLanguage();
	Row row;
	row.cause = stunned ? DeathCause::None : victim.getDeathCause();
	if (!attacker && !stunned && row.cause == DeathCause::None)
	{
		row.cause = DeathCause::Other;
	}
	if (attacker && row.cause == DeathCause::None)
	{
		row.attacker.text = attacker->getName(lang);
		row.attacker.color = nameColor(attacker);
	}
	row.victim.text = victim.getName(lang);
	row.victim.color = nameColor(&victim);
	row.weapon = weapon;
	row.stunned = stunned;
	if (_rows.size() >= 5) _rows.pop_front();
	_rows.push_back(std::move(row));
}

void KillLog::renderRow(Row &row, int width, const SDL_Color *palette)
{
	auto *mod = _game->getMod();
	const int iconRoom = 22, padding = 3, gap = 3;
	const int budget = std::max(2, width - 8 - 2*padding - 2*gap - iconRoom);
	Text attacker(budget, 16), victim(budget, 16);
	for (Text *label : {&attacker, &victim})
	{
		label->initText(mod->getFont("FONT_BIG"), mod->getFont("FONT_SMALL"), _game->getLanguage());
		label->setColor(0);
	}
	auto measure = [&](Name &name, Text &label)
	{
		if (!row.hdFont)
		{
			label.setText(name.text);
			return label.getTextWidth();
		}
		name.hdText = Unicode::convUtf8ToUtf32(name.text);
		auto &font = HdUi::instance().font(true);
		return (int)std::ceil(font.measure(name.hdText, font.sizeForCapHeight(nameHeight * row.scale)) / row.scale);
	};
	int a = measure(row.attacker, attacker), v = measure(row.victim, victim);
	a = std::min(a, budget - std::min(v, budget/2));
	v = std::min(v, budget-a);
	const int height = row.hdFont ? 13 : std::clamp(std::max(attacker.getTextHeight(), victim.getTextHeight()) + 2, 12, 18);
	const int attackerSpace = row.attacker.text.empty() ? 0 : a + gap;
	row.image = std::make_unique<Surface>(padding*2 + attackerSpace + iconRoom + gap + v, height);
	row.image->setPalette(palette);
	row.image->drawRect(0, 0, row.image->getWidth(), height, paletteIndex(palette, 0x151920));
	const int iconX = padding + attackerSpace;
	row.attacker.x = padding;
	row.attacker.width = a;
	row.victim.x = iconX + iconRoom + gap;
	row.victim.width = v;
	if (!row.hdFont)
	{
		if (a) paintName(*row.image, attacker, padding, a, palette, row.attacker.color);
		paintName(*row.image, victim, row.victim.x, v, palette, row.victim.color);
	}
	if (row.stunned)
	{
		paintStun(*row.image, iconX + iconRoom/2, paletteIndex(palette, 0xffdc54));
	}
	else if (row.cause == DeathCause::Bleeding)
	{
		const int cx = iconX + iconRoom / 2, cy = height / 2;
		const Uint8 red = paletteIndex(palette, 0xff5050);
		for (int dy = -4; dy <= 2; ++dy)
		{
			const int half = (dy + 4) / 2;
			row.image->drawLine(cx-half, cy+dy, cx+half, cy+dy, red);
		}
		row.image->drawLine(cx-2, cy+3, cx+2, cy+3, red);
	}
	else if (row.cause == DeathCause::Fire)
	{
		const int cx = iconX + iconRoom / 2, cy = height / 2;
		const Uint8 outer = paletteIndex(palette, 0xff762b), inner = paletteIndex(palette, 0xffda53);
		const char *flame[] = {"   *   ", "  **   ", "  *** *", " **** *", "*******", "*******", " ***** ", "  ***  "};
		for (int y = 0; y < 8; ++y)
			for (int x = 0; x < 7; ++x)
				if (flame[y][x] == '*')
					row.image->setPixel(cx+x-3, cy+y-4, y >= 4 && x >= 2 && x <= 3 ? inner : outer);
	}
	else if (row.cause != DeathCause::None)
	{
		// Seven-pixel pictograms: blast, smoke, acid, falling debris, and an unattributed death.
		const char *mask = nullptr;
		int rgb = 0xe7e7e7;
		switch (row.cause)
		{
		case DeathCause::Explosion: mask = "*  *  *" " * * * " "  ***  " "** * **" "  ***  " " * * * " "*  *  *"; rgb = 0xffc15a; break;
		case DeathCause::Smoke: mask = " *   * " "  * *  " " *   * " "       " "  ***  " " ***** " "*******"; break;
		case DeathCause::Acid: mask = "  ***  " "  * *  " "  * *  " " *   * " " * * * " "* *** *" "*******"; rgb = 0x94df66; break;
		case DeathCause::Collapse: mask = " **  **" " **  **" "   *   " "   *   " " * * * " "  ***  " "*** ***"; break;
		default: mask = "  ***  " " ***** " "*******" "** * **" " *** * " "  ***  " "  * *  "; break;
		}
		const Uint8 ink = paletteIndex(palette, rgb);
		for (int y = 0; y < 7; ++y)
			for (int x = 0; x < 7; ++x)
				if (mask[7*y+x] == '*')
					row.image->setPixel(iconX + iconRoom/2 - 3 + x, height/2 - 3 + y, ink);
	}
	else
	{
		const auto *item = mod->getItem(row.weapon);
		const auto *set = mod->getSurfaceSet("BIGOBS.PCK", false);
		if (!item || !set || row.scale < 2 || !attachHdIcon(*row.image, item, set, iconX, iconRoom, row.scale))
		{
			const Surface *sprite = item && set ? set->getFrame(item->getBigSprite()) : nullptr;
			paintIcon(*row.image, sprite, iconX, iconRoom, paletteIndex(palette, 0xf0f0ef));
		}
	}
	row.screenWidth = width;
}

void KillLog::blit(SDL_Surface *screen, const SDL_Color *palette, int right)
{
	const Uint32 now = SDL_GetTicks();
	const Uint32 lifetime = 1000u * std::clamp(_style.custom, 1, 120);
	while (!_rows.empty() && _rows.front().image && now - _rows.front().born >= lifetime)
		_rows.pop_front();
	if (_rows.empty()) return;
	const int width = right - 4;
	const int scale = HdUi::scale();
	const bool hdFont = scale > 0 && HdUi::instance().hasFonts();
	int y = 5;
	for (Row &row : _rows)
	{
		if (!row.image) row.born = now;
		if (!row.image || row.screenWidth != width || row.scale != scale || row.hdFont != hdFont)
		{
			row.scale = scale;
			row.hdFont = hdFont;
			renderRow(row, width, palette);
		}
		row.image->setX(width - row.image->getWidth());
		row.image->setY(y);
		row.image->blit(screen);
		if (hdFont)
		{
			auto &ui = HdUi::instance();
			for (const Name *name : {&row.attacker, &row.victim})
			{
				if (name->hdText.empty()) continue;
				const int x = row.image->getX() + name->x;
				ui.setClip(x, y, name->width, row.image->getHeight());
				ui.drawTtfCentred(name->hdText, true, nameHeight, x, y, name->width, row.image->getHeight(),
					0xff000000u | name->color, 0xc0000000u);
				ui.clearClip();
			}
		}
		y += row.image->getHeight() + 1;
	}
}
}
