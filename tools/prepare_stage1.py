"""Reproduce the stage-one core from the pinned final source; hand-written UI stays intact."""
from pathlib import Path
import hashlib
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'stage1'
BASE = '7eda44a1650feab415416960d046120ab7f3280e'


def original(path):
    return subprocess.check_output(['git', 'show', f'{BASE}:{path}'], cwd=ROOT).decode('utf-8')


def write(path, text):
    target = OUT / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text.rstrip('\r\n') + '\n', encoding='utf-8', newline='\n')


def entries(text, name):
    """Find top-level C initializer entries, respecting comments and quoted strings."""
    match = re.search(r'\b' + name + r'\s*\[[^\]]*\]\s*=\s*\{', text)
    if not match:
        raise ValueError(name)
    start = match.end()
    depth, pos, begin, items = 0, start, None, []
    while pos < len(text):
        if text.startswith('/*', pos):
            pos = text.index('*/', pos + 2) + 2
            continue
        if text.startswith('//', pos):
            pos = text.index('\n', pos) + 1
            continue
        ch = text[pos]
        if ch in '\"\'':
            quote = ch
            pos += 1
            while text[pos] != quote:
                pos += 2 if text[pos] == '\\' else 1
        elif ch == '{':
            if depth == 0:
                begin = pos
            depth += 1
        elif ch == '}':
            if depth == 0:
                return start, pos, items
            depth -= 1
            if depth == 0:
                items.append(text[begin:pos + 1])
        pos += 1
    raise ValueError('Unclosed array: ' + name)


def replace_array(text, name, choose):
    start, end, items = entries(text, name)
    selected = choose(items)
    return text[:start] + '\n    ' + ',\n    '.join(selected) + ',\n' + text[end:]


def main():
    hashes = []
    copied = ['include/game_types.h', 'include/game.h', 'include/economy.h',
              'include/save.h', 'include/user_io.h', 'include/evolution.h',
              'include/environment.h', 'include/legacy.h', 'include/buffs.h',
              'src/game_internal.h', 'src/game.c', 'src/economy.c', 'src/save.c',
              'src/species.c', 'src/evolution.c', 'src/environment.c',
              'src/prestige.c', 'src/legacy.c', 'src/buffs.c', 'data/balance.h']
    for path in copied:
        source = original(path)
        hashes.append((path, hashlib.sha256(source.encode()).hexdigest()))
        text = source
        if path == 'include/game_types.h':
            # Existing identifiers keep their numbers; only the iterable content range shrinks.
            text = text.replace('    SPECIES_COUNT\n', '    SPECIES_COUNT = 5\n')
            text = text.replace('    MUTATION_COUNT\n', '    MUTATION_COUNT = 8\n')
            text = text.replace('    ENV_COUNT\n', '    ENV_COUNT = 2\n')
            text = '/* Stage 1: IDs and shared layout inherited; active data range is 5/8/2. */\n' + text
        elif path == 'src/species.c':
            text = replace_array(text, 'k_species', lambda a: a[:5])
            text = replace_array(text, 'k_keystones', lambda a: a[:5])
            text = replace_array(text, 'k_main_lineage', lambda a: a[:2] + [a[-1]])
            text = replace_array(text, 'k_speciation_rules', lambda a: a[:4] + [a[-1]])
        elif path == 'src/evolution.c':
            text = replace_array(text, 'k_mutations', lambda a: a[:8])
            text = replace_array(text, 'k_synergies', lambda a: a[:3] + [a[4]])
        elif path == 'src/environment.c':
            text = replace_array(text, 'k_environments', lambda a: a[:2])
        elif path == 'data/balance.h':
            text = text.replace('#define SAVE_VERSION 11', '#define SAVE_VERSION 1001')
        elif path == 'src/save.c':
            text = text.replace("'T','O','L','S','V','0','0','1'", "'T','O','L','S','1','0','0','1'")
            # Stage-one files cannot inject disabled late-game state or hidden content.
            # Insert immediately at the known validation entry, before any dereference.
            anchor = 'static int valid_game(const GameState *game)\n{'
            assert anchor in text
            text = text.replace(anchor, anchor + '''
    if (!game || game->phase != PHASE_RUNNING || game->run.era != 1
        || game->run.active_species_count != 1 || game->run.knowledge != 0.0
        || game->legacy.evolution_points != 0 || game->run.reward_claimed
        || game->run.capacity_levels != 0 || game->run.reserve_levels != 0
        || game->run.insight_levels != 0 || game->run.buff_visible
        || game->run.buff_active_time_left != 0.0) return 0;
    for (int i = 0; i < 4; ++i) if (game->legacy.levels[i] != 0) return 0;
    for (int i = 0; i < MAX_SPECIES; ++i) {
        if (game->run.tech_levels[i] != 0) return 0;
        if (i >= SPECIES_COUNT && (game->run.discovered_species[i]
            || game->legacy.codex_species[i])) return 0;
    }
    for (int i = MUTATION_COUNT; i < MAX_MUTATIONS; ++i) {
        if (game->run.discovered_mutations[i] || game->legacy.codex_mutations[i]) return 0;
        for (int slot = 0; slot < MAX_ACTIVE_SPECIES; ++slot)
            if (game->run.active_species[slot].mutations[i]) return 0;
    }
''')
        elif path == 'src/game.c':
            text = text.replace('    buffs_init_run(game);', '    /* Stage 1 does not spawn late-game reward pickups. */')
            text = text.replace('    buffs_update(&next, FIXED_STEP_SECONDS);', '')
            anchor = '    if (!game) return result(ACTION_INVALID_TARGET, 0.0, -1);'
            assert anchor in text
            text = text.replace(anchor, anchor + '''
    /* Closed allowlist: hidden late-game actions are rejected at the A boundary. */
    if (action.type < ACTION_CLICK_ATP || action.type > ACTION_SPECIATE
        || (action.type == ACTION_SPECIATE && action.option != 0))
        return result(ACTION_INVALID_TARGET, 0.0, -1);
''')
        write(path, text)
    for rel in ['assets/fonts/ui_zh.ttf', 'assets/tex/morph/coccus.png',
                'assets/tex/morph/rod.png', 'assets/tex/morph/eukaryote.png']:
        dst = OUT / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / 'final' / rel, dst)
    write('PROVENANCE.md', '''# 第一阶段版与完整版本的对应关系

本目录是 2026-12-11 从当前完整版本裁剪出的第一阶段原型，不是对历史提交日期的复原。
源基线：`''' + BASE + '''`。完整工程在并列的 final/ 目录，两者分别构建。

- A：game/economy/save 沿用原实现；game 增加基础动作白名单并停用限时奖励推进。
- B：五个物种（ID 0–4）、八个突变（ID 0–7）、常态海洋和全球变暖（ID 0–1）。
  表项数值、分化前置、固定步、价格和产率公式沿用基线。保留四条低阶共振。
- C：沿用 1280×720 画布、原配色与三类生物插画，重新整理成基础主页面和两个选择面板。
  仍使用 ui_init/ui_update/ui_render/ui_shutdown 和 GameAction/ActionResult 接口。
- 共享枚举保留原 ID，数组上限与结构布局保留，便于对照源码。
  legacy/prestige/buffs 等依赖保留作公式链接所需的扩展接口，第一阶段不开放其操作。
- 单槽存档仅在本目录 saves/stage1.sav；magic 与 SAVE_VERSION=1001 独立，
  不导入、不读取完整版个人数据目录；读档拒绝未开放内容与永久升级。
- stage1 内的制作人员字段和报告成员信息由用户填写；不推断身份或个人经历。

## 基线文件 SHA256（Git 中存储的 UTF-8 文本）

| 原路径 | SHA256 |
| --- | --- |
''' + ''.join(f'| `{p}` | `{h}` |\n' for p, h in hashes))
    print('Prepared stage1: 20 inherited files, reduced data, isolated saves, 4 assets.')


if __name__ == '__main__':
    main()
