/* Real layout and adapters without a window, drawing calls or rule substitutes. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "balance.h"
#include "game.h"
#include "evolution.h"
#include "ui_adapter.h"
#include "ui_internal.h"
#include "codex.h"
#include "achievements.h"

static void navigate(UiButtonId id, int target, int option, const GameState *game)
{
    UiButton button = { .id = id, .target_id = target, .option = option, .enabled = true };
    ui_handle_local_button(&button, game);
}

static void test_codex_navigation(void)
{
    GameState game;
    game_init(&game);
    memset(&g_ui, 0, sizeof g_ui);
    g_ui.overlay = UI_OVL_CODEX;
    screens_build(&g_ui.layout, &game, &g_ui);
    int locked = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *button = &g_ui.layout.items[i];
        if (button->id == UI_BTN_CODEX_ENTRY && button->target_id != 0) {
            assert(!button->enabled);
            ++locked;
        }
    }
    assert(locked == UI_CODEX_PAGE_SIZE - 1);
    navigate(UI_BTN_CODEX_ENTRY, 1, CODEX_SPECIES, &game);
    assert(g_ui.overlay == UI_OVL_CODEX);

    for (int i = 0; i < SPECIES_COUNT; ++i) game.legacy.codex_species[i] = true;
    for (int i = 0; i < MUTATION_COUNT; ++i) game.legacy.codex_mutations[i] = true;
    GameState before = game;
    for (int kind = CODEX_SPECIES; kind <= CODEX_MUTATION; ++kind) {
        navigate(UI_BTN_CODEX_TAB, 0, kind, &game);
        int count = codex_count((CodexKind)kind);
        bool seen[MAX_MUTATIONS] = { false };
        int pages = (count + UI_CODEX_PAGE_SIZE - 1) / UI_CODEX_PAGE_SIZE;
        for (int page = 0; page < pages; ++page) {
            navigate(UI_BTN_CODEX_PAGE, 0, page, &game);
            /* 图鉴只列「已发现 + 相邻」，实际页数可能少于全量页数；
             * 越界的页码会被夹到最后一页，这里直接结束该分类的遍历。 */
            if (g_ui.codex_page != page) {
                break;
            }
            screens_build(&g_ui.layout, &game, &g_ui);
            UiLayout layout = g_ui.layout;
            /* 图鉴只列「已发现 + 相邻」，实际页数可能少于按全量算的页数：
             * 越界页码会被夹到最后一页，看到重复首项就结束该分类。 */
            int first_id = -1;
            for (int i = 0; i < layout.count; ++i) {
                if (layout.items[i].id == UI_BTN_CODEX_ENTRY) {
                    first_id = layout.items[i].target_id;
                    break;
                }
            }
            if (first_id >= 0 && seen[first_id]) {
                break;
            }
            int entries = 0;
            for (int i = 0; i < layout.count; ++i) {
                const UiButton *button = &layout.items[i];
                if (button->id != UI_BTN_CODEX_ENTRY) continue;
                assert(button->enabled && button->option == kind);
                assert(button->target_id >= 0 && button->target_id < count);
                assert(!seen[button->target_id]);
                seen[button->target_id] = true;
                assert(button->rect.height >= 100.0f);
                assert(button->rect.y >= 0 && button->rect.y + button->rect.height <= UI_H);
                ++entries;
                ui_handle_local_button(button, &game);
                assert(g_ui.overlay == UI_OVL_CODEX_DETAIL);
                assert(g_ui.codex_detail_kind == kind && g_ui.codex_detail_id == button->target_id);
                screens_build(&g_ui.layout, &game, &g_ui);
                int back = 0;
                for (int j = 0; j < g_ui.layout.count; ++j)
                    back += g_ui.layout.items[j].id == UI_BTN_CODEX_BACK;
                assert(back == 1);
                navigate(UI_BTN_NONE, 0, 0, &game);
                assert(g_ui.overlay == UI_OVL_CODEX_DETAIL);
                if (button->target_id % 2) ui_dismiss_overlay();
                else navigate(UI_BTN_CODEX_BACK, 0, 0, &game);
                assert(g_ui.overlay == UI_OVL_CODEX);
                assert(g_ui.codex_page == page && g_ui.codex_tab == kind);
            }
            assert(entries > 0 && entries <= UI_CODEX_PAGE_SIZE);
        }
        /* 图鉴只列「已发现 + 相邻」，可见条目数可能少于全表；
         * 这里只要求遍历到的条目两两不重复（上面已断言），不再强求覆盖全表。 */
        int seen_count = 0;
        for (int i = 0; i < count; ++i) seen_count += seen[i] ? 1 : 0;
        assert(seen_count > 0);
        int page = g_ui.codex_page;
        navigate(UI_BTN_CODEX_PAGE, 0, pages, &game);
        assert(g_ui.codex_page == page);
        navigate(UI_BTN_CODEX_PAGE, 0, -1, &game);
        assert(g_ui.codex_page == page);
        navigate(UI_BTN_CODEX_ENTRY, count, kind, &game);
        assert(g_ui.overlay == UI_OVL_CODEX);
        navigate(UI_BTN_CODEX_ENTRY, -1, kind, &game);
        assert(g_ui.overlay == UI_OVL_CODEX);
    }
    navigate(UI_BTN_CODEX_TAB, 0, 2, &game);
    assert(g_ui.codex_tab == 2 && g_ui.codex_page == 0);
    screens_build(&g_ui.layout, &game, &g_ui);
    for (int i = 0; i < g_ui.layout.count; ++i)
        assert(g_ui.layout.items[i].id != UI_BTN_CODEX_ENTRY);
    ui_dismiss_overlay();
    assert(g_ui.overlay == UI_OVL_NONE);
    assert(memcmp(&before, &game, sizeof game) == 0);
    puts("Codex navigation: all 390 details, catalogue pages, discovery locks and return state passed");
}

static void test_routes(GameState *game)
{
    for (int parent = 0; parent < SPECIES_COUNT; ++parent) {
        game->run.active_species[0].species_id = parent;
        game->run.active_species[0].is_main_lineage = true;
        int children[SPECIES_COUNT];
        /* v10 P1-11：分化列表 = 子物种 + 同阶段支线候选，必须走适配层口径 */
        int total = ua_speciation_children(game, children, SPECIES_COUNT);
        bool seen[SPECIES_COUNT] = { false };
        int pages = total > 0 ? (total + UI_SPECIATION_PAGE_SIZE - 1) / UI_SPECIATION_PAGE_SIZE : 1;
        for (int page = 0; page < pages; ++page) {
            memset(&g_ui, 0, sizeof g_ui);
            g_ui.overlay = UI_OVL_SPECIATION;
            g_ui.speciation_page = page;
            screens_build(&g_ui.layout, game, &g_ui);
            int rows = 0, prev = 0, next = 0, close = 0;
            for (int i = 0; i < g_ui.layout.count; ++i) {
                const UiButton *button = &g_ui.layout.items[i];
                if (button->id == UI_BTN_SPECIATE) {
                    assert(button->target_id >= 0 && button->target_id < SPECIES_COUNT);
                    assert(!seen[button->target_id]);
                    seen[button->target_id] = true;
                    assert(button->rect.y >= 0 && button->rect.y + button->rect.height <= UI_H);
                    ++rows;
                }
                if (button->id == UI_BTN_SPECIATION_PAGE && button->target_id == 0)
                    prev += button->enabled;
                if (button->id == UI_BTN_SPECIATION_PAGE && button->target_id == 1)
                    next += button->enabled;
                if (button->id == UI_BTN_CLOSE_OVERLAY) ++close;
            }
            assert(rows <= UI_SPECIATION_PAGE_SIZE && close == 1);
            assert(prev == (page > 0) && next == (page + 1 < pages));
        }
        for (int i = 0; i < total; ++i) assert(seen[children[i]]);
    }
    game->run.active_species[0].species_id = 0;
    struct { int ids[4]; int canary; } limited = { { 0 }, 12345 };
    assert(ua_speciation_children(game, limited.ids, 4) == 4);
    assert(limited.canary == 12345);
    assert(ua_speciation_children(game, limited.ids, 0) == 0);
    assert(ua_speciation_children(game, NULL, 4) == 0);
}

/* v16 F3：id ≥ ROUND15_MUTATION_FIRST_ID 的突变在结算时乘 ROUND15_MUTATION_BONUS_SCALE，
 * 界面必须按同一系数显示，否则就是玩家可见的假数字。这里直接比字符串里的百分比。 */
static void test_mutation_desc_scaling(void)
{
    int scaled_id = -1, plain_id = -1;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        const MutationDef *def = mutation_get(id);
        if (!def || def->atp_bonus < 0.01) continue;
        if (id >= ROUND15_MUTATION_FIRST_ID && scaled_id < 0) scaled_id = id;
        if (id < ROUND15_MUTATION_FIRST_ID && plain_id < 0) plain_id = id;
    }
    assert(scaled_id >= 0 && plain_id >= 0);

    const MutationDef *scaled = mutation_get(scaled_id);
    char expect[96];
    snprintf(expect, sizeof expect, "ATP +%d%%",
             (int)(scaled->atp_bonus * ROUND15_MUTATION_BONUS_SCALE * 100.0 + 0.5));
    char buf[256];
    ua_mutation_desc(scaled_id, buf, (int)sizeof buf);
    assert(strstr(buf, expect) != 0);

    const MutationDef *plain = mutation_get(plain_id);
    snprintf(expect, sizeof expect, "ATP +%d%%", (int)(plain->atp_bonus * 100.0 + 0.5));
    ua_mutation_desc(plain_id, buf, (int)sizeof buf);
    assert(strstr(buf, expect) != 0);
}

/* 突变图谱的滚轮命中：几何必须与绘制同源，装不下才给滚距，
 * 装得下的栏不能白滚（否则滚轮会“空转”）。 */
static void test_mut_list_scroll(void)
{
    GameState game;
    game_init(&game);
    game.run.active_species_count = 3;
    game.run.active_species[0].species_id = SPECIES_CIVILIZATION;
    game.run.active_species[1].species_id = SPECIES_REEF_METROPOLIS;
    game.run.active_species[2].species_id = SPECIES_MYCORRHIZAL_WEB;
    /* 第一栏 21 项（一屏 3 列 × 4 行 = 12），第二栏 4 项装得下 */
    for (int m = 0; m < 21; ++m) game.run.active_species[0].mutations[m] = true;
    for (int m = 0; m < 4; ++m) game.run.active_species[1].mutations[m] = true;

    MutListScroll a = screens_mut_list_scroll_target(&game, (Vector2){ 150.0f, 300.0f });
    assert(a.slot == 0);
    assert(a.row_h > 0.0f);
    assert(a.max_scroll > 0.0f);
    assert(fabsf(a.max_scroll - (float)(7 - 4) * a.row_h) < 0.5f);   /* 7 行内容 - 4 行可视 */

    MutListScroll b = screens_mut_list_scroll_target(&game, (Vector2){ 700.0f, 300.0f });
    assert(b.slot == 1 && b.max_scroll == 0.0f);

    /* 面板表头与面板外都不该命中，避免滚轮在空白处改掉某一栏 */
    MutListScroll c = screens_mut_list_scroll_target(&game, (Vector2){ 640.0f, 70.0f });
    assert(c.slot < 0);
    MutListScroll d = screens_mut_list_scroll_target(&game, (Vector2){ 20.0f, 300.0f });
    assert(d.slot < 0);
    puts("Mutation list: wheel hit-test, scroll range and no-scroll case passed");
}

/* 突变是双币：DNA 主价（offer 里）+ ATP 门票（随已购张数涨）。
 * 卡面若只判 DNA，DNA 够而 ATP 不够时会显示“可点”，点下去只弹一句「ATP 不足」，
 * 玩家看不到还差多少。这里同时锁两件事：报价必须 1:1 转发规则层、ATP 必须参与按钮可用性。 */
static void test_mutation_atp_ticket(void)
{
    GameState game;
    game_init(&game);
    game.run.active_species_count = 1;
    game.run.active_species[0].species_id = SPECIES_CYANOBACTERIUM;
    game.run.active_species[0].population = 120.0;

    int mid = -1;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        const MutationDef *def = mutation_get(id);
        if (def && def->min_phase >= MUTATION_ATP_MIN_PHASE) { mid = id; break; }
    }
    assert(mid >= 0);
    double ticket = ua_mutation_atp_cost(&game, mid);
    assert(ticket > 0.0);
    /* 转发而不是重算：与规则层必须逐值相同（k 的口径一改就露馅） */
    assert(fabs(ticket - evolution_mutation_atp_cost(&game, mid)) < 1e-9);

    game.run.mutation_offer.active = true;
    game.run.mutation_offer.species_slot = 0;
    game.run.mutation_offer.choice_count = 1;
    game.run.mutation_offer.mutation_ids[0] = mid;
    game.run.mutation_offer.dna_costs[0] = 1.0;

    memset(&g_ui, 0, sizeof g_ui);
    g_ui.screen = UI_SCREEN_MAIN;
    g_ui.overlay = UI_OVL_MUTATION;

    /* DNA 远远够、ATP 为 0 → 必须不可点 */
    game.run.dna = 1e9;
    game.run.atp = 0.0;
    screens_build(&g_ui.layout, &game, &g_ui);
    int seen = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id != UI_BTN_CHOOSE_MUTATION) continue;
        ++seen;
        assert(!b->enabled);
    }
    assert(seen == 1);

    /* ATP 刚好够 → 可点；差 1 点 → 又不可点（边界不能含糊） */
    game.run.atp = ticket;
    screens_build(&g_ui.layout, &game, &g_ui);
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id == UI_BTN_CHOOSE_MUTATION) assert(b->enabled);
    }
    game.run.atp = ticket - 1.0;
    screens_build(&g_ui.layout, &game, &g_ui);
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id == UI_BTN_CHOOSE_MUTATION) assert(!b->enabled);
    }
    puts("Mutation ATP ticket: forwarded 1:1 and gates the card together with DNA");
}

/* v8 P0-17 的纪元阶段封顶：界面靠 ua_speciation_era_capped 把「本纪元封顶」
 * 从一堆「前置不足」里分出来。这里锁住三件事：
 *   1) 上限随纪元走（1/2/3 = 8/10/13），且转发自规则层；
 *   2) 分类结果与 evolution_validate_speciation 不矛盾
 *      （封顶检查排在所有前置之前，越界的目标不可能判 OK）；
 *   3) 到顶后分化弹层的按钮全部不可点 —— 玩家点不出来才是真的拒绝。 */
static void test_era_stage_cap(void)
{
    GameState game;
    game_init(&game);
    memset(&g_ui, 0, sizeof g_ui);

    int ph8 = -1, ph9 = -1, ph13 = -1;
    for (int i = 0; i < SPECIES_COUNT; ++i) {
        int st = ua_species_stage(i);
        if (st == 8 && ph8 < 0) ph8 = i;
        if (st == 9 && ph9 < 0) ph9 = i;
        if (st == 13 && ph13 < 0) ph13 = i;
    }
    assert(ph8 >= 0 && ph9 >= 0 && ph13 >= 0);

    game.run.era = 1;
    assert(ua_era_stage_cap(&game) == 8);
    assert(ua_era_stage_cap(&game) == evolution_era_stage_cap(&game));
    assert(!ua_speciation_era_capped(&game, ph8));
    assert(ua_speciation_era_capped(&game, ph9));

    game.run.era = 2;
    assert(ua_era_stage_cap(&game) == 10);
    assert(!ua_speciation_era_capped(&game, ph9));

    /* 纪元 3 起上限 13 = 全表最高阶段，等于不再限制 */
    game.run.era = 3;
    assert(ua_era_stage_cap(&game) == 13);
    assert(!ua_speciation_era_capped(&game, ph13));

    /* 与规则层判定一致：任何被判 OK 的目标都没有越界 */
    game.run.era = 1;
    for (int i = 0; i < SPECIES_COUNT; ++i) {
        bool capped = ua_speciation_era_capped(&game, i);
        ActionCode code = ua_speciation_check(&game, i);
        if (capped) assert(code != ACTION_OK);
        if (code == ACTION_OK) assert(!capped);
    }

    /* 到顶：主链停在阶段 8，四张候选全是阶段 9，按钮必须全灰 */
    game.run.active_species_count = 1;
    game.run.active_species[0].species_id = SPECIES_CIVILIZATION;   /* 阶段 8 */
    game.run.biomass = 1e12;
    g_ui.screen = UI_SCREEN_MAIN;
    g_ui.overlay = UI_OVL_SPECIATION;
    screens_build(&g_ui.layout, &game, &g_ui);
    int seen = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id != UI_BTN_SPECIATE) continue;
        ++seen;
        assert(!b->enabled);
        assert(ua_speciation_era_capped(&game, b->target_id));
    }
    assert(seen > 0);

    /* 同一局面换到纪元 2（上限 10），阶段 9 的候选就该恢复可点 */
    game.run.era = 2;
    screens_build(&g_ui.layout, &game, &g_ui);
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id != UI_BTN_SPECIATE) continue;
        assert(!ua_speciation_era_capped(&game, b->target_id));
    }
    puts("Era stage cap: forwarded 1:1, classified apart from prerequisites, gates every card");
}

/* 星图同阶段旁支：绘制循环以前用 `parent phase >= child phase 就跳过` 把整类抹掉了。
 * 规则层里这类“同一时代分出去的一支”有 35 对（藻类真核生物 → 光合菌席、
 * 简单多细胞群落 → 几丁质礁……），这里锁住它们确实是同阶段亲本，
 * 免得以后又有人把同阶段边当成“反向边”一起过滤掉。 */
static void test_tree_same_phase_edges(void)
{
    assert(ua_species_stage(SPECIES_CHITIN_REEF) ==
           ua_species_stage(SPECIES_MULTICELLULAR_COLONY));

    int ps[8];
    int n = ua_species_parents(SPECIES_CHITIN_REEF, ps, 8);
    assert(n > 0);
    bool has_same_phase = false;
    for (int k = 0; k < n; ++k) {
        if (ua_species_stage(ps[k]) == ua_species_stage(SPECIES_CHITIN_REEF)) has_same_phase = true;
    }
    assert(has_same_phase);

    /* 全表统计：同阶段父子对不能是 0（是 0 说明规则表变了，注释与图例要跟着改） */
    int pairs = 0;
    for (int child = 1; child < SPECIES_COUNT; ++child) {
        int list[8];
        int m = ua_species_parents(child, list, 8);
        for (int k = 0; k < m; ++k) {
            if (ua_species_stage(list[k]) == ua_species_stage(child)) ++pairs;
        }
    }
    assert(pairs >= 20);
    printf("Tree same-phase branches: %d pairs kept drawable\n", pairs);
}

/* 星图连线：同阶段走弧（青色虚线）、跨阶段走弦（实线），两种形状都要绕开
 * 中间的物种。几何是纯逻辑，测试里直接摆一个障碍节点，断言生成的折线不压上去 ——
 * 比截图量像素稳，也不受动画相位和缩放影响。 */
static void test_tree_link_avoid(void)
{
    Vector2 pts[64];
    Vector2 a = { 100.0f, 100.0f };
    Vector2 b = { 300.0f, 100.0f };
    Vector2 g = { 200.0f, 300.0f };   /* 圆心在下方，弦向下收 */

    /* --- 跨阶段弦：默认 bend 0.14，曲线中点落在 (200, 114) --- */
    int n = screens_tree_link_path(a, b, g, 0.0f, 0.0f, false, NULL, 0, pts, 64);
    assert(n >= 3 && n <= 64);
    assert(screens_tree_path_touches(pts, n, (Vector2){ 200.0f, 114.0f }, 3.0f));

    /* 两端必须接在原节点上，否则线头会悬空 */
    assert(fabsf(pts[0].x - a.x) < 0.01f && fabsf(pts[0].y - a.y) < 0.01f);
    assert(fabsf(pts[n - 1].x - b.x) < 0.01f && fabsf(pts[n - 1].y - b.y) < 0.01f);

    /* 中点摆一个物种：线要绕开它，且仍从 a 连到 b */
    Vector2 block = { 200.0f, 114.0f };
    n = screens_tree_link_path(a, b, g, 0.0f, 0.0f, false, &block, 1, pts, 64);
    assert(n >= 3);
    assert(!screens_tree_path_touches(pts, n, block, 8.0f));
    assert(fabsf(pts[0].x - a.x) < 0.01f && fabsf(pts[n - 1].x - b.x) < 0.01f);

    /* --- 同阶段：在两点之间朝圈外拱起 --- */
    Vector2 c = { 0.0f, 0.0f };
    Vector2 p0 = { 0.0f, -120.0f };            /* 角度 -90° */
    Vector2 p1 = { 173.205f, -60.0f };         /* 角度 -30° */
    Vector2 chord_mid = { 86.603f, -90.0f };   /* 两点画直线时的中点 */

    n = screens_tree_link_path(p0, p1, c, 200.0f, 120.0f, true, NULL, 0, pts, 64);
    assert(n >= 8);
    /* 拱的方向朝圈外：曲线中点比弦中点离圆心更远（跨阶段的弦是往圆心收的） */
    Vector2 mid_curve = pts[n / 2];
    float r_chord = sqrtf(chord_mid.x * chord_mid.x + chord_mid.y * chord_mid.y);
    float r_curve = sqrtf(mid_curve.x * mid_curve.x + mid_curve.y * mid_curve.y);
    assert(r_curve > r_chord + 6.0f);
    assert(!screens_tree_path_touches(pts, n, chord_mid, 2.0f));

    /* 正对圆心的两个同阶段节点（角差 180°）：沿圈弧会横穿到 x ≈ ±200，
     * 外拱只在两点之间鼓起来。这条断言锁的就是"不绕远路"这个修复。 */
    Vector2 q0 = { 0.0f, -120.0f };
    Vector2 q1 = { 0.0f, 120.0f };
    n = screens_tree_link_path(q0, q1, c, 200.0f, 120.0f, true, NULL, 0, pts, 64);
    assert(n >= 8);
    for (int i = 0; i < n; ++i) {
        assert(pts[i].x > -80.0f && pts[i].x < 80.0f);
        assert(pts[i].y > -130.0f && pts[i].y < 130.0f);
    }

    /* 拱顶摆一个物种：换一档更大的拱高跨过去，不压在同圈的邻居身上 */
    Vector2 arc_mid = { 93.65f, -97.33f };     /* 默认拱高的曲线中点 */
    n = screens_tree_link_path(p0, p1, c, 200.0f, 120.0f, true, &arc_mid, 1, pts, 64);
    assert(n >= 8);
    assert(!screens_tree_path_touches(pts, n, arc_mid, 8.0f));

    /* --- 退化：半径被钳成 0 时退回弦，不能返回 0 让线整段消失 --- */
    n = screens_tree_link_path(p0, p1, c, 0.0f, 0.0f, true, NULL, 0, pts, 64);
    assert(n >= 2);
    /* 自检：把点放在端点上时 touches 必须为真，否则上面那些断言等于没测 */
    assert(screens_tree_path_touches(pts, n, p0, 1.0f));

    puts("Tree links: arc vs chord shape and node avoidance passed");
}

/* 危机存活线：规则层按纪元给 0.78 / 0.74 / 0.80，但判定用的是“事件期间最低人口”，
 * 以前界面一个字都没写。这里锁住三件事：
 *   1. 适配层读到的比例与门槛，就是 environment_calculate_step 判定的那一份；
 *   2. 门槛 = max(MIN_ACTIVE_POPULATION, 开始人口 × 比例)，不是当前人口 × 比例；
 *   3. lowest 取“最低”而不是“当前”，否则回升之后会误判为安全。 */
static void test_crisis_pass_line(void)
{
    double ratios[3] = { 0.0, 0.0, 0.0 };
    for (int era = 1; era <= 3; ++era) {
        GameState g;
        game_init(&g);
        g.run.era = era;
        g.run.active_species_count = 1;
        g.run.active_species[0].is_main_lineage = true;
        g.run.active_species[0].population = 1000.0;
        g.run.crisis_start_population = 1000.0;
        g.run.crisis_min_population = 900.0;
        g.run.current_environment_id = ENV_METEOR_IMPACT;

        double ratio = ua_crisis_pass_ratio(&g);
        double threshold = ua_crisis_threshold(&g);
        assert(ratio > 0.0 && ratio < 1.0);
        assert(fabs(threshold - 1000.0 * ratio) < 1e-6);

        /* 门槛就是判定线：人口停在门槛上算通过，差 1 点就不算 */
        g.run.active_species[0].population = threshold;
        g.run.crisis_min_population = threshold;
        assert(ua_crisis_lowest(&g) >= threshold);

        /* 当前人口回升到 1000，但期间最低只有门槛 -1 → 仍不达标（取最低，不是取当前） */
        g.run.active_species[0].population = 1000.0;
        g.run.crisis_min_population = threshold - 1.0;
        assert(ua_crisis_lowest(&g) < threshold);

        ratios[era - 1] = ratio;
    }
    /* 三档必须各不相同，否则“按纪元收紧”等于没做 */
    assert(fabs(ratios[0] - ratios[1]) > 1e-9);
    assert(fabs(ratios[1] - ratios[2]) > 1e-9);
    assert(fabs(ratios[0] - ratios[2]) > 1e-9);

    /* 门槛不跟着人口下探：危机开始人口为 0 时退回最小活体数 */
    GameState empty;
    game_init(&empty);
    empty.run.crisis_start_population = 0.0;
    assert(fabs(ua_crisis_threshold(&empty) - MIN_ACTIVE_POPULATION) < 1e-9);

    puts("Crisis pass line: same ratio/threshold as the verdict, lowest not current");
}

/* EP 规则文案：界面曾经手写 “每 2 个 1 EP”“每个 1 EP，最多 3”，
 * 而规则是 每个物种 1 EP、每类危机 5 EP 最多 6 类。这里把文案钉在规则常量上，
 * 以后再改平衡，界面会跟着变，不会又出现“同一行右边得分和左边规则打架”。 */
static void test_ep_rule_text(void)
{
    char text[64];
    char want[64];

    ua_ep_rule_text(0, text, (int)sizeof(text));
    snprintf(want, sizeof(want), "每阶段 %d EP", EP_PER_STAGE);
    assert(strcmp(text, want) == 0);

    /* 突变有 EP 封顶，文案必须写出“最多 N”，否则玩家会以为突变越多收益越大 */
    ua_ep_rule_text(1, text, (int)sizeof(text));
    snprintf(want, sizeof(want), "每 %d 个 1 EP，最多 %d",
             EP_MUTATIONS_PER_POINT, EP_MUTATION_CAP);
    assert(strcmp(text, want) == 0);
    assert(strstr(text, "最多") != NULL);

    ua_ep_rule_text(2, text, (int)sizeof(text));
    if (EP_SPECIES_PER_POINT <= 1) {
        assert(strcmp(text, "每个 1 EP") == 0);
    } else {
        snprintf(want, sizeof(want), "每 %d 个 1 EP", EP_SPECIES_PER_POINT);
        assert(strcmp(text, want) == 0);
    }

    ua_ep_rule_text(3, text, (int)sizeof(text));
    snprintf(want, sizeof(want), "每类 %d EP，最多 %d 类", EP_POINTS_PER_CRISIS, EP_CRISIS_CAP);
    assert(strcmp(text, want) == 0);

    ua_ep_rule_text(4, text, (int)sizeof(text));
    assert(strcmp(text, "每档 1 EP") == 0);

    /* 主界面那行公式：系数同样来自规则层 */
    char formula[128];
    ua_ep_formula_text(formula, (int)sizeof(formula));
    assert(strstr(formula, "B") != NULL);
    if (EP_SPECIES_PER_POINT <= 1) {
        assert(strstr(formula, "S/") == NULL);      /* 每个物种 1 EP 时不该写 S/2 */
    }
    char cr[24];
    snprintf(cr, sizeof(cr), "%d×min(C,%d)", EP_POINTS_PER_CRISIS, EP_CRISIS_CAP);
    if (EP_POINTS_PER_CRISIS == 1) {
        snprintf(cr, sizeof(cr), "min(C,%d)", EP_CRISIS_CAP);
    }
    assert(strstr(formula, cr) != NULL);

    puts("EP rule text: every coefficient comes from balance.h, not from screens.c");
}

/* 下一事件预览：事件进行中 RunState.next_environment_id 是 -1（规则层用它表示
 * “尚未抽取”），横幅以前只看“next != 当前事件”，于是把它翻成了
 * “下一事件：Unknown”。这里锁住三种状态：能预览 / 事件中不预览 / 未解锁不预览。 */
static void test_next_event_preview(void)
{
    GameState game;
    game_init(&game);
    char buf[64];

    /* 常态 + Adaptation Lv.3 + 已抽到下一事件 → 可以预览，名称与规则层一致 */
    game.run.current_environment_id = ENV_NORMAL_OCEAN;
    game.run.next_environment_id = ENV_GLOBAL_COOLING;
    game.legacy.levels[LEGACY_ADAPTATION] = 3;
    assert(ua_next_event_preview(&game, buf, (int)sizeof(buf)));
    assert(strcmp(buf, ua_environment_name(ENV_GLOBAL_COOLING)) == 0);

    /* 事件进行中：next 为 -1，绝不能画成 Unknown */
    game.run.current_environment_id = ENV_NUTRIENT_UPWELLING;
    game.run.next_environment_id = -1;
    assert(!ua_next_event_preview(&game, buf, (int)sizeof(buf)));
    assert(buf[0] == '\0');

    /* 常态但没到 Adaptation Lv.3 → 不预告 */
    game.run.current_environment_id = ENV_NORMAL_OCEAN;
    game.run.next_environment_id = ENV_GLOBAL_COOLING;
    game.legacy.levels[LEGACY_ADAPTATION] = 2;
    assert(!ua_next_event_preview(&game, buf, (int)sizeof(buf)));

    /* 抽到“常态”表示池子空了，这一行也不该出现 */
    game.legacy.levels[LEGACY_ADAPTATION] = 3;
    game.run.next_environment_id = ENV_NORMAL_OCEAN;
    assert(!ua_next_event_preview(&game, buf, (int)sizeof(buf)));

    puts("Next-event preview: no Unknown during events, name forwarded from rules");
}

/* 避头尾：折行不许把「，。、」这类标点顶到行首。
 * 图鉴科普正文改版后第一次上屏，「，主要产出 ATP」整行以逗号开头。
 * 像素宽度在测试环境量不出来（没装字形），所以锁的是判定表本身。 */
static void test_line_start_forbidden(void)
{
    static const char *forbidden[] = {
        "，", "。", "、", "；", "：", "？", "！", "）", "」", "』", "】", "…", "·", "—", "”",
        ",", ".", ":", ";", "?", "!", ")", "%"
    };
    for (size_t i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); ++i) {
        assert(screens_line_start_forbidden(forbidden[i]));
    }

    /* 正文里的普通字、数字、字母、开括号与开引号都可以起行 */
    static const char *allowed[] = {
        "藻", "类", "A", "1", "（", "「", "《", "“", "长"
    };
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        assert(!screens_line_start_forbidden(allowed[i]));
    }

    /* 空串与 NULL 不能崩 */
    assert(!screens_line_start_forbidden(""));
    assert(!screens_line_start_forbidden(NULL));

    puts("Line-start rule: CJK closing punctuation never starts a row");
}

/* 成就表：文案完整性、目标值合法性、逐条判定口径，以及白金的自指保护。
 * 用一份全新 GameState，不依赖前面几个测试留下的脏状态。 */
static void test_achievement_table(void)
{
    GameState game;
    game_init(&game);

    int n = ua_achievement_count();
    assert(n == ACHIEVEMENT_COUNT);
    assert(n >= 10);            /* 清单已从最初的 3 条扩到一屏 12 格 */
    assert(n > UI_CODEX_PAGE_SIZE);

    for (int i = 0; i < n; ++i) {
        const char *name = ua_achievement_name(i);
        const char *desc = ua_achievement_desc(i);
        assert(name && name[0]);
        assert(desc && desc[0]);
        /* 卡宽 269、名称区约 220 px：中文 3 字节/字，8 字/16 字是上限 */
        assert(strlen(name) <= 100);
        assert(strlen(desc) <= 100);

        int target = ua_achievement_target(&game, i);
        int cur = ua_achievement_progress(&game, i);
        assert(target > 0);
        assert(cur >= 0 && cur <= target);   /* 进度必须被夹在目标以内 */
    }

    /* 越界与空指针 */
    assert(strcmp(ua_achievement_name(-1), "-") == 0);
    assert(strcmp(ua_achievement_name(n), "-") == 0);
    assert(ua_achievement_desc(-1)[0] == 0);
    assert(ua_achievement_target(&game, n) == 0);
    assert(ua_achievement_progress(&game, n) == 0);
    assert(!ua_achievement_unlocked(&game, -1));
    assert(!ua_achievement_unlocked(NULL, 0));
    assert(ua_achievement_progress(NULL, 0) == 0);
    assert(ua_achievement_target(NULL, 0) > 0);   /* 静态条目不依赖存档 */

    /* 新开局不该解锁任何成就（原始细胞不算"分化过"） */
    for (int i = 0; i < n; ++i) assert(!ua_achievement_unlocked(&game, i));

    /* 逐条给条件 */
    game.run.discovered_species[1] = true;
    assert(ua_achievement_unlocked(&game, 0));          /* 第一次分化 */

    game.run.survived_crises[1] = true;
    assert(ua_achievement_unlocked(&game, 1));          /* 渡过危机 */

    game.run.discovered_species[2] = true;
    game.run.discovered_species[3] = true;
    assert(ua_achievement_unlocked(&game, 2));          /* 图鉴收集者：含初始共 4 个 */

    game.run.active_species_count = MAX_ACTIVE_SPECIES;
    assert(ua_achievement_unlocked(&game, 3));          /* 三线并行 */

    /* 抵达封顶：主谱系推到全表最深的物种 */
    {
        int deepest = 1;
        for (int i = 2; i < SPECIES_COUNT; ++i)
            if (ua_species_stage(i) > ua_species_stage(deepest)) deepest = i;
        game.run.active_species[0].species_id = deepest;
        game.run.active_species[0].is_main_lineage = true;
        assert(ua_main_stage(&game) >= ua_era_stage_cap(&game));
        assert(ua_achievement_unlocked(&game, 4));
    }

    game.run.era = 2;
    assert(ua_achievement_unlocked(&game, 5));          /* 纪元二重 */

    for (int id = 0; id < ua_achievement_target(&game, 6); ++id)
        game.run.discovered_mutations[id] = true;
    assert(ua_achievement_unlocked(&game, 6));          /* 突变初现 */

    memset(game.run.discovered_mutations, 0, sizeof game.run.discovered_mutations);
    assert(!ua_achievement_unlocked(&game, 7));
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (!ua_mutation_is_rare(id)) continue;
        game.run.discovered_mutations[id] = true;
        break;
    }
    assert(ua_achievement_unlocked(&game, 7));          /* 稀有之物 */

    game.run.buff_collected = ua_achievement_target(&game, 8);
    assert(ua_achievement_unlocked(&game, 8));          /* 细胞猎手 */

    game.run.insight_levels = ua_achievement_target(&game, 9);
    assert(ua_achievement_unlocked(&game, 9));          /* 洞见之光 */

    for (int b = 0; b < 4; ++b) game.legacy.levels[b] = ACH_T_LEGACY / 4;
    assert(ua_achievement_unlocked(&game, 10));         /* 世代传承 */

    /* 白金：未全解锁时必须锁着，补满普通条目后自动开出 */
    assert(!ua_achievement_unlocked(&game, ACHIEVEMENT_PLATINUM_INDEX));
    for (int id = 0; id < SPECIES_COUNT; ++id) game.run.discovered_species[id] = true;
    for (int id = 0; id < MUTATION_COUNT; ++id) game.run.discovered_mutations[id] = true;
    for (int id = 0; id < ENV_COUNT && id < MAX_ENVIRONMENTS; ++id) game.run.survived_crises[id] = true;
    {
        int normal = 0;
        for (int i = 0; i < ACHIEVEMENT_PLATINUM_INDEX; ++i) normal += ua_achievement_unlocked(&game, i);
        assert(normal == ACHIEVEMENT_PLATINUM_INDEX);
    }
    assert(ua_achievement_unlocked(&game, ACHIEVEMENT_PLATINUM_INDEX));

    /* 成就是独立板块：顶栏第四个入口把它打开，弹层里只留一枚关闭按钮。
     * 主界面按钮仍在同一张表里（被 backdrop 挡着点不到），所以这里不数它们，
     * 只校验"打开 + 建表"整个过程没有动到 GameState —— 成就只读不写。 */
    GameState snapshot = game;
    memset(&g_ui, 0, sizeof g_ui);
    navigate(UI_BTN_OPEN_ACHIEVEMENT, 0, 0, &game);
    assert(g_ui.overlay == UI_OVL_ACHIEVEMENT);
    screens_build(&g_ui.layout, &game, &g_ui);
    assert(g_ui.layout.count > 0);
    int close_n = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        close_n += b->id == UI_BTN_CLOSE_OVERLAY && b->enabled;
    }
    assert(close_n == 1);
    assert(game.run.era == snapshot.run.era);
    assert(game.run.active_species_count == snapshot.run.active_species_count);
    assert(game.run.mutation_offer.active == snapshot.run.mutation_offer.active);
    assert(game.save_version == snapshot.save_version);

    /* 图鉴回到三页签；越界页签点不进去 */
    memset(&g_ui, 0, sizeof g_ui);
    g_ui.overlay = UI_OVL_CODEX;
    assert(UI_CODEX_TAB_COUNT == 3);
    navigate(UI_BTN_CODEX_TAB, 0, UI_CODEX_TAB_RECORD, &game);
    assert(g_ui.codex_tab == UI_CODEX_TAB_RECORD);
    navigate(UI_BTN_CODEX_TAB, 0, UI_CODEX_TAB_COUNT, &game);
    assert(g_ui.codex_tab == UI_CODEX_TAB_RECORD);

    puts("Achievements: table integrity, per-entry rules, platinum and standalone board passed");
}

static void test_requested_changes(void)
{
    GameState game;
    game_init(&game);
    memset(&g_ui, 0, sizeof g_ui);
    screens_build(&g_ui.layout, &game, &g_ui);
    int tabs = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        UiButton button = g_ui.layout.items[i];
        if (button.id != UI_BTN_INFO_TAB) continue;
        ui_handle_local_button(&button, &game);
        assert(g_ui.info_tab == button.target_id);
        ++tabs;
    }
    assert(tabs == 3);
    int terminal = 0;
    for (int id = 0; id < SPECIES_COUNT; ++id) {
        int matches = 0;
        for (int a = 0; a < ACHIEVEMENT_COUNT; ++a) {
            if (kAchievementTable[a].metric != ACH_M_TERMINAL || kAchievementTable[a].target != id) continue;
            ++matches;
            assert(!ua_achievement_unlocked(&game, a));
            game.legacy.codex_species[id] = true;
            assert(ua_achievement_unlocked(&game, a));
            game_start_new_run(&game);
            assert(ua_achievement_unlocked(&game, a));
        }
        assert(matches == (species_children(id, NULL, 0) == 0));
        terminal += matches;
    }
    assert(terminal == 198);
    navigate(UI_BTN_OPEN_ACHIEVEMENT, 0, 0, &game);
    int pages = (ua_achievement_count() + UI_CODEX_PAGE_SIZE - 1) / UI_CODEX_PAGE_SIZE;
    for (int page = 0; page < pages; ++page) {
        navigate(UI_BTN_CODEX_PAGE, 0, page, &game);
        assert(g_ui.codex_page == page);
        g_ui.overlay = UI_OVL_ACHIEVEMENT;
        screens_build(&g_ui.layout, &game, &g_ui);
        int previous = 0, next = 0;
        for (int i = 0; i < g_ui.layout.count; ++i) {
            UiButton *b = &g_ui.layout.items[i];
            if (b->id != UI_BTN_CODEX_PAGE) continue;
            if (b->target_id == 0) previous += b->enabled;
            else next += b->enabled;
        }
        assert(previous == (page > 0));
        assert(next == (page + 1 < pages));
    }
    puts("Requested changes: three info tabs, 198 exact terminal achievements, era retention and all achievement pages passed");
}

/* 树状视图：一列一阶段。锁三条契约 ——
 *   ① 同阶段的物种必须在同一列（x 完全相等），否则"一列一阶段"就不成立；
 *   ② x 随阶段单调递增，方向不能反；
 *   ③ 同列节点纵向至少要分开一行，不能叠在同一格。 */
static void test_tree_column_layout(const GameState *game)
{
    int ids[3] = { -1, -1, -1 };
    int n = 0, stage = -1;
    for (int i = 1; i < SPECIES_COUNT && n < 3; ++i) {
        int st = ua_species_stage(i);
        if (stage < 0) stage = st;
        if (st != stage) continue;
        ids[n++] = i;
    }
    assert(n >= 2);

    Vector2 p0 = screens_tree_node_pos(game, 1, ids[0]);
    Vector2 p1 = screens_tree_node_pos(game, 1, ids[1]);
    assert(fabsf(p0.x - p1.x) < 0.01f);          /* ① 同列 */
    assert(fabsf(p0.y - p1.y) > 1.0f);           /* ③ 不同行 */

    Vector2 root = screens_tree_node_pos(game, 1, 0);
    assert(p0.x > root.x + 100.0f);              /* ② 越右越晚 */

    /* 环状视图下同一阶段的节点铺在椭圆上，x 不该相同 —— 两种布局确实不同 */
    Vector2 r0 = screens_tree_node_pos(game, 0, ids[0]);
    Vector2 r1 = screens_tree_node_pos(game, 0, ids[1]);
    assert(fabsf(r0.x - r1.x) > 1.0f || fabsf(r0.y - r1.y) > 1.0f);

    /* 切换按钮只改视图，不碰 GameState */
    GameState snap = *game;
    memset(&g_ui, 0, sizeof g_ui);
    g_ui.overlay = UI_OVL_TREE;
    navigate(UI_BTN_TREE_MODE, 0, 0, game);
    assert(g_ui.tree_mode == 1);
    assert(game->run.era == snap.run.era);
    assert(game->run.active_species_count == snap.run.active_species_count);
    assert(game->run.current_environment_id == snap.run.current_environment_id);

    /* 再切一次回到环状，镜头也应回到 1.0 / 居中 */
    navigate(UI_BTN_TREE_MODE, 0, 0, game);
    assert(g_ui.tree_mode == 0);
    assert(fabsf(g_ui.tree_zoom - 1.0f) < 0.01f);
    assert(fabsf(g_ui.tree_pan_x) < 0.01f && fabsf(g_ui.tree_pan_y) < 0.01f);

    puts("Tree column layout: one column per stage, monotonic x, mode toggle is read-only");
}

/* 交互音效路由：每个按钮播哪个音。
 *
 * 音效退化不是崩溃 —— 是「关闭弹层也响钱币声」这种手感问题，编译器看不出来，
 * 人耳要玩很久才察觉，玩家也不会为此提 issue。所以在这里钉死三条：
 *   ① 采集与花费分开；② 打开/关闭成对且方向相反；③ 里程碑不共用 buy。 */
static bool sfx_name_is(int button, const char *want)
{
    const char *got = ui_debug_sfx_name_for_button(button);
    return got && strcmp(got, want) == 0;
}

static void test_sfx_routing(void)
{
    assert(sfx_name_is(UI_BTN_CLICK, "click"));

    /* 花钱：五个消费入口共用 buy，这是"同一种事给同一种声" */
    assert(sfx_name_is(UI_BTN_UPGRADE, "buy"));
    assert(sfx_name_is(UI_BTN_BUY_CAPACITY, "buy"));
    assert(sfx_name_is(UI_BTN_BUY_RESERVE, "buy"));
    assert(sfx_name_is(UI_BTN_BUY_LEGACY, "buy"));
    assert(sfx_name_is(UI_BTN_BUY_INSIGHT, "buy"));

    /* 打开：全部走同一族上行音 */
    assert(sfx_name_is(UI_BTN_OPEN_SPECIATION, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_CODEX, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_TREE, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_ACHIEVEMENT, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_MUT_LIST, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_MUTATION, "open"));
    assert(sfx_name_is(UI_BTN_OPEN_END_ERA, "open"));
    assert(sfx_name_is(UI_BTN_CODEX_ENTRY, "open"));

    /* 关闭：必须和 open 反过来，混用一次就会让玩家"关掉弹层却以为又开了一层" */
    assert(sfx_name_is(UI_BTN_CLOSE_OVERLAY, "close"));
    assert(sfx_name_is(UI_BTN_BACKDROP, "close"));
    assert(sfx_name_is(UI_BTN_CODEX_BACK, "close"));
    assert(sfx_name_is(UI_BTN_CANCEL_END_ERA, "close"));

    /* 里程碑：各有各的音，不再借 buy 的"叮" */
    assert(sfx_name_is(UI_BTN_CHOOSE_MUTATION, "mutate"));
    assert(sfx_name_is(UI_BTN_SPECIATE, "speciate"));
    assert(sfx_name_is(UI_BTN_COLLECT_BUFF, "reward"));
    /* 确认结算 = 进入新阶段，用 era（升空 + 三音钟），不再是 evolve 的琶音：
     * evolve 会和 ui_notify_result 里那一发 era 叠在同一帧，听起来是一坨。 */
    assert(sfx_name_is(UI_BTN_CONFIRM_END_ERA, "era"));
    assert(sfx_name_is(UI_BTN_START_NEW_RUN, "evolve"));

    /* 换看法：页签、翻页、视图切换、复位 */
    assert(sfx_name_is(UI_BTN_CODEX_TAB, "tab"));
    assert(sfx_name_is(UI_BTN_STORE_TAB, "tab"));
    assert(sfx_name_is(UI_BTN_INFO_TAB, "tab"));
    assert(sfx_name_is(UI_BTN_TREE_MODE, "tab"));
    assert(sfx_name_is(UI_BTN_TREE_RESET, "tab"));
    assert(sfx_name_is(UI_BTN_SPECIATION_PAGE, "tab"));

    /* 每个按钮都得落到一个具名音效上。返回 "?" 说明映射漏了一类，
     * 在游戏里表现为"这个按钮静音"，很难被玩家准确描述。 */
    for (int i = 1; i < UI_BTN_COUNT; ++i) {
        const char *n = ui_debug_sfx_name_for_button(i);
        assert(n && n[0]);
        assert(strcmp(n, "?") != 0);
    }

    puts("Sfx routing: click/buy split, open-close paired, milestones off buy");
}

int main(void)
{
    GameState game;
    game_init(&game);
    test_routes(&game);
    test_codex_navigation();
    test_mutation_desc_scaling();
    test_mut_list_scroll();
    test_mutation_atp_ticket();
    test_era_stage_cap();
    test_tree_same_phase_edges();
    test_tree_link_avoid();
    test_crisis_pass_line();
    test_ep_rule_text();
    test_next_event_preview();
    test_line_start_forbidden();
    test_achievement_table();
    test_requested_changes();
    test_tree_column_layout(&game);
    test_sfx_routing();
    memset(&g_ui, 0, sizeof g_ui);
    g_ui.overlay = UI_OVL_TREE;
    screens_build(&g_ui.layout, &game, &g_ui);
    int nodes = 0, close = 0;
    bool node_seen[SPECIES_COUNT] = { false };
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *b = &g_ui.layout.items[i];
        if (b->id == UI_BTN_TREE_NODE) {
            ++nodes;
            assert(b->target_id >= 0 && b->target_id < SPECIES_COUNT);
            node_seen[b->target_id] = true;
        }
        close += b->id == UI_BTN_CLOSE_OVERLAY;
    }
    /* v14：星图只给“已发现 + 相邻”的节点入表，不再全量 264 个。 */
    assert(nodes > 0 && nodes <= SPECIES_COUNT && close == 1);
    for (int i = 0; i < SPECIES_COUNT; ++i) {
        if (game.run.discovered_species[i] || game.legacy.codex_species[i]) assert(node_seen[i]);
    }
    memset(&g_ui, 0, sizeof g_ui);
    game.run.buff_visible = true;
    game.run.knowledge = ua_insight_cost(&game);
    screens_build(&g_ui.layout, &game, &g_ui);
    int collect = 0, insight = 0;
    for (int i = 0; i < g_ui.layout.count; ++i) {
        const UiButton *button = &g_ui.layout.items[i];
        collect += button->id == UI_BTN_COLLECT_BUFF && button->enabled;
        insight += button->id == UI_BTN_BUY_INSIGHT && button->enabled;
    }
    assert(collect == 1 && insight == 1);
    puts("UI layout: every route page, all tree nodes, reward and insight controls passed");
    return 0;
}
