"""Слияние OXCE 8.7.2 (upstream/oxce-plus b98e252da) с hd-render: решает 13 конфликтов в 10 файлах и правит места,
которых git не показывает (копии логики движка в AIModule.cpp). Разбор - docs/research/oxce-8.7.2.md.

    git merge --no-commit --no-ff upstream/oxce-plus        # остановится на конфликтах
    py -3 docs/research/oxce-8.7.2-resolve.py <корень дерева>

Каждая замена проверяет, что её место нашлось ровно один раз: если hd-render ушла вперёд, скрипт упадёт, а не испортит файл.
"""
import io
import re
import sys

root = sys.argv[1]


def rd(p):
    return io.open(root + '/' + p, encoding='utf-8', newline='').read().replace('\r\n', '\n')


def wr(p, s):
    io.open(root + '/' + p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n'))


def resolve(p, picks):
    n = [0]

    def f(m):
        r = picks[n[0]]
        n[0] += 1
        return m.group(1) if r == 'ours' else m.group(2) if r == 'theirs' else r

    s = re.sub(r'<<<<<<< HEAD\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n', f, rd(p), flags=re.S)
    assert n[0] == len(picks), (p, n[0])
    assert '<<<<<<<' not in s
    wr(p, s)


def sub(p, a, b):
    s = rd(p)
    assert s.count(a) == 1, (p, a[:70], s.count(a))
    wr(p, s.replace(a, b))


B = 'src/Battlescape/'

resolve(B + 'AIModule.cpp', ["""\
				(!LOSRequired || _unit->hasVisibleUnit(bu)) &&
				// AI3-F (bench): OXCE_AI_BOT_SPECIAL - the bot's psi only at a target it sees, which the amp may target
				(!botPsi || (bu->getVisible() && item->getRules()->isTargetAllowed(bu->getFaction(), _unit->getFaction()))))
"""])
resolve(B + 'BattlescapeGame.cpp', ['theirs', 'theirs'])
resolve(B + 'BattlescapeState.cpp', ["""\
	// the AI test bench doesn't autosave: its generated battle has a UFO without a mission, which can't be saved
	if (_autosave > 0 && !_save->isPreview() && !AiProbe::harness() && !_battleGame->isBusy())
""", 'theirs'])
resolve(B + 'MeleeAttackBState.cpp', ["""\
	int height = _target->getFloatHeight() + (_target->getHeight() / 2) - _target->getTerrainLevel(_parent->getSave());
	_voxel = _target->getPositionVexels() + Position(0, 0, height);
	// a target on a raised tile of the top level (rock, crate) sticks out above the map: aim at the topmost voxel instead
	_voxel.z = std::min<int>(_voxel.z, _parent->getSave()->getMapSizeZ() * Position::TileZ - 1);
"""])
resolve(B + 'Pathfinding.cpp', ['theirs'])
resolve(B + 'TileEngine.cpp', ['theirs', 'ours', """\
					unit->setTurnsSinceSpottedByFaction(bu->getFaction(), 0);
					unit->setTurnsLeftSpottedForSnipersByFaction(
						bu->getFaction(),
						std::max(bu->getSpotterDuration(), unit->getTurnsLeftSpottedForSnipersByFaction(bu->getFaction()))
					); // defaults to 0 = no information given to snipers
					if (bu->getFaction() != unit->getFaction())
					{
						unit->updateHonestKnownPosition(bu->getFaction(), _save, BattleUnit::AI_REVEAL_REACTION, bu, gotHit ? 1 : 0, bu->checkViewSector(unit->getPosition()) ? 1 : 0); // AI2-H FAIR KNOWLEDGE: an honest sighting (h5: a = got hit, b = in sector)
					}
"""])
# ошибка 8.7.2: высота берётся под ногами юнита и тогда, когда ИИ спрашивает про другую клетку
sub(B + 'TileEngine.cpp', """\
	const bool freeLineSeen = !diag;

	int targetMinHeight = targetVoxel.z - tile->getTerrainLevel();
""", """\
	const bool freeLineSeen = !diag;

	// OXCE 8.7.2: a big unit stands on the highest of its tiles. A hypothetical unit (the AI asks about a tile where it does
	// not stand) is measured on the tile asked about - upstream takes the tile under its feet
	const int terrainLevel = tileUnit == potentialUnit ? potentialUnit->getTerrainLevel(_save) : tile->getTerrainLevel();
	int targetMinHeight = targetVoxel.z - terrainLevel;
""")
resolve('src/Savegame/BattleItem.cpp', ['theirs'])
resolve('src/Savegame/SavedBattleGame.cpp', ['theirs'])
resolve('src/Savegame/SavedGame.cpp', ['ours'])
resolve('src/version.h', ['ours'])
sub('src/version.h', 'unofficial fork of OXCE 8.7.1', 'unofficial fork of OXCE 8.7.2')

# этих мест git не показывает: AiKnownPlace и knownMeleeRange повторяют Tile::getOverlappingUnit и validMeleeRange
sub(B + 'AIModule.cpp',
    'return below && unit->getHeight() + unit->getFloatHeight() - below->getTerrainLevel() > static_cast<int>(TUO_NORMAL);',
    'return below && unit->getHeight() + unit->getFloatHeight() - unit->getTerrainLevel(save) > static_cast<int>(TUO_NORMAL);')
sub(B + 'AIModule.cpp',
    'if (bu && bu->getHeight() + bu->getFloatHeight() - below->getTerrainLevel() <= static_cast<int>(TUO_NORMAL))',
    'if (bu && bu->getHeight() + bu->getFloatHeight() - bu->getTerrainLevel(save) <= static_cast<int>(TUO_NORMAL))')
sub(B + 'AIModule.cpp',
    '!covers(targetTile->getPosition()) && belowTargetTile->getTerrainLevel() <= -16)',
    '!covers(targetTile->getPosition()) && covers(belowTargetTile->getPosition()) && target->getTerrainLevel(_save) <= -16)')
print('ok')
