#include "profile.h"
/*
 * ui_adapter.c  ——  ui_adapter.h 的真实实现（集成版）
 *
 * 设计原则（01 §1、03 提案）：
 *   - 每个函数都是无副作用纯查询：不改 GameState，不消耗随机数。
 *   - 数值一律转发到 B 的规则函数或 A 的 economy 函数，绝不在这里重写公式。
 *   - 只有“界面文案”和“成就判定”这类 UI 语义留在本文件，因为 B 不提供文本接口。
 *
 * 与 mock_adapter.c 的差别：所有数据来自 A/B 真实实现，不再有假表。
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui_adapter.h"

#include "balance.h"
#include "economy.h"
#include "environment.h"
#include "evolution.h"
#include "legacy.h"
#include "codex.h"
#include "achievements.h"

/* ================= A 侧：经济与单轮升级 ================= */

double ua_insight_cost(const GameState *game)
{
    return evolution_insight_cost(game);
}

double ua_insight_multiplier(const GameState *game)
{
    return evolution_insight_multiplier(game);
}

double ua_insight_next_multiplier(const GameState *game)
{
    if (!game) return 1.0;
    /* 规则层只暴露"当前倍率"，下一级就是再叠一层 2% 的乘算 */
    return evolution_insight_multiplier(game) * (1.0 + INSIGHT_BONUS_PER_LEVEL);
}

double ua_knowledge_rate(const GameState *game)
{
    if (!game) return 0.0;
    double sum = 0.0;
    for (int i = 0; i < game->run.active_species_count && i < MAX_ACTIVE_SPECIES; ++i) {
        SpeciesRates r = evolution_calculate_species_rates(game, i);
        sum += r.knowledge_per_second;
    }
    return sum;
}

double ua_buff_duration(int buff_type)
{
    /* 只转发 balance.h 的常量，倍率与刷新规则仍归 B 的 buffs.c */
    switch (buff_type) {
    case BUFF_PRODUCTION:        return BUFF_PRODUCTION_DURATION;
    case BUFF_PRODUCTION_STRONG: return BUFF_STRONG_DURATION;
    case BUFF_CLICK:             return BUFF_CLICK_DURATION;
    default:                     return 0.0;
    }
}

double ua_run_upgrade_cost(const GameState *game, RunUpgradeType type)
{
    if (!game) return 0.0;
    double cost = economy_upgrade_cost(game, type, game->run.run_upgrade_levels[type]);
    return cost; /* INFINITY 表示已满级，调用方用 isfinite 判断 */
}

/* ---- 扩张：容量（种群上限）与储备（危机减伤）----
 * 两者都不在 RunUpgradeType 里，各有独立等级。价格与效果全在 evolution.c /
 * balance.h，这里只做转发；百分比折算也只用规则层给的常量，不另写公式。 */

int ua_capacity_level(const GameState *game) { return game ? game->run.capacity_levels : 0; }
int ua_reserve_level(const GameState *game)  { return game ? game->run.reserve_levels : 0; }

double ua_capacity_atp_cost(const GameState *game)
{
    if (!game) return 0.0;
    /* 与 ua_run_upgrade_cost 同一约定：不能再买就返回 INFINITY */
    if (CAPACITY_MAX_LEVEL >= 0 && game->run.capacity_levels >= CAPACITY_MAX_LEVEL) return INFINITY;
    return evolution_capacity_atp_cost(game);
}

double ua_capacity_biomass_cost(const GameState *game)
{
    return game ? evolution_capacity_biomass_cost(game) : 0.0;
}

double ua_reserve_atp_cost(const GameState *game)
{
    if (!game) return 0.0;
    /* v9 P0-20：储备 26 级硬顶，满级后不再报价，避免"花钱买 0 收益" */
    if (RESERVE_MAX_LEVEL >= 0 && game->run.reserve_levels >= RESERVE_MAX_LEVEL) return INFINITY;
    return evolution_reserve_cost(game);
}

double ua_capacity_cap_bonus(const GameState *game)
{
    int lv = game ? game->run.capacity_levels : 0;
    return CAPACITY_GAIN_PER_LEVEL * (double)lv;
}

double ua_reserve_reduction(const GameState *game)
{
    int lv = game ? game->run.reserve_levels : 0;
    /* 与 environment.c 同源：0.94^lv，最低 0.20 保留伤害 */
    return 1.0 - reserve_damage_scale(lv);
}

double ua_capacity_step(void) { return CAPACITY_GAIN_PER_LEVEL; }
double ua_reserve_step(void)  { return 1.0 - RESERVE_REDUCTION_STEP; }

const char *ua_run_upgrade_title(RunUpgradeType type)
{
    switch (type) {
    case UPGRADE_METABOLISM:   return "代谢效率";
    case UPGRADE_REPRODUCTION: return "繁殖能力";
    default:                   return "基因复制";
    }
}

const char *ua_run_upgrade_effect(const GameState *game, RunUpgradeType type, char *buf, int buf_size)
{
    int level = game ? game->run.run_upgrade_levels[type] : 0;
    double m = economy_run_multiplier(type, level);
    switch (type) {
    case UPGRADE_METABOLISM:
        snprintf(buf, (size_t)buf_size, "自动 ATP 与点击收益 ×%.2f", m);
        break;
    case UPGRADE_REPRODUCTION:
        snprintf(buf, (size_t)buf_size, "种群增长与生物量 ×%.2f", m);
        break;
    default:
        snprintf(buf, (size_t)buf_size, "DNA 产出 ×%.2f", m);
        break;
    }
    return buf;
}

void ua_total_rates(const GameState *game, double out[3])
{
    out[0] = out[1] = out[2] = 0.0;
    if (!game) return;
    for (int i = 0; i < game->run.active_species_count; ++i) {
        SpeciesRates r = evolution_calculate_species_rates(game, i);
        out[0] += r.atp_per_second;
        out[1] += r.biomass_per_second;
        out[2] += r.dna_per_second;
    }
}

double ua_click_atp(const GameState *game)
{
    return economy_click_atp(game);
}

/* ================= B 侧：物种 ================= */

const char *ua_species_name(int species_id)
{
    const CodexEntry *entry = codex_entry(CODEX_SPECIES, species_id);
    return entry ? entry->name : "未知物种";
}

const char *ua_ecology_name(int species_id)
{
    switch (species_ecology(species_id)) {
    case ECO_PRIMITIVE:      return "原始";
    case ECO_PHOTOSYNTHETIC: return "光合";
    case ECO_CHEMOSYNTHETIC: return "化能";
    case ECO_HETEROTROPHIC:  return "异养";
    case ECO_MULTICELLULAR:  return "多细胞";
    case ECO_EXTREMOPHILE:   return "极端环境";
    default:                 return "未知";
    }
}

const char *ua_stage_name(int stage)
{
    /* B 的内容到第 11 阶（超越）。名称是界面文案，与 species_phase 序号对应。 */
    static const char *names[12] = {
        "原始生命", "原核生物", "真核生物", "多细胞生物",
        "组织分化", "共生超级个体", "认知生物圈", "智慧生命",
        "技术圈", "文明", "太空时代", "超越"
    };
    if (stage < 0 || stage > 11) return "未知阶段";
    return names[stage];
}

int ua_species_stage(int species_id)
{
    return species_phase(species_id);
}

void ua_species_rates(const GameState *game, int species_slot, SpeciesRates *out)
{
    if (!out) return;
    if (!game) {
        memset(out, 0, sizeof *out);
        return;
    }
    *out = evolution_calculate_species_rates(game, species_slot);
}

static const char *trait_name(int t)
{
    static const char *names[TRAIT_COUNT] = { "耐热", "耐寒", "微光", "耐氧", "耐毒" };
    if (t < 0 || t >= TRAIT_COUNT) return "-";
    return names[t];
}

const char *ua_fitness_breakdown(const GameState *game, int species_slot, char *buf, int buf_size)
{
    if (!game || species_slot < 0 || species_slot >= game->run.active_species_count) {
        snprintf(buf, (size_t)buf_size, "无活跃物种");
        return buf;
    }
    int env = game->run.current_environment_id;
    if (env <= 0) {
        snprintf(buf, (size_t)buf_size, "常态环境 · 无筛选");
        return buf;
    }
    int trait = environment_damage_trait(env);
    int score = trait >= 0 ? evolution_slot_trait_total(game, species_slot, (EnvironmentTrait)trait)
                           : 0;
    int diff = environment_difficulty(env);
    double mult = environment_multiplier_for_slot(game, species_slot);
    double prod = environment_production_scale(env);
    int used;
    if (trait < 0) {
        used = snprintf(buf, (size_t)buf_size, "无对应特征 · 难度 %d → ×%.2f", diff, mult);
    } else {
        used = snprintf(buf, (size_t)buf_size, "%s %d 对难度 %d → ×%.2f",
                        trait_name(trait), score, diff, mult);
    }
    if (prod < 0.999 && used > 0 && used < buf_size) {
        snprintf(buf + used, (size_t)(buf_size - used), " · 产出 ×%.2f", prod);
    }
    return buf;
}

/* ================= B 侧：分化 ================= */

int ua_speciation_children(const GameState *game, int *out, int max_out)
{
    if (!game || !out || max_out <= 0) return 0;
    if (game->run.active_species_count <= 0) return 0;
    /* v14 W5：主谱系一次分化只给“3 张方向卡 + 1 张主链保底”，
     * 由规则层统一决定；校验仍走 evolution_validate_speciation。 */
    int count = evolution_speciation_offers(game, 0, out, max_out);
    return count < max_out ? count : max_out;
}

int ua_species_parents(int species_id, int *out, int max_out)
{
    if (!out || max_out <= 0 || species_id < 0 || species_id >= SPECIES_COUNT) return 0;
    int n = 0;
    for (int p = 0; p < SPECIES_COUNT && n < max_out; ++p) {
        if (species_has_parent(species_id, p)) out[n++] = p;
    }
    return n;
}

int ua_max_species_stage(void)
{
    int mx = 0;
    for (int i = 0; i < SPECIES_COUNT; ++i) {
        int st = species_phase(i);
        if (st > mx) mx = st;
    }
    return mx;
}

int ua_species_child_list(int parent_id, int *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    return species_children(parent_id, out, max_out);
}

double ua_speciation_cost(const GameState *game, int target_species_id)
{
    if (!game) return 0.0;
    return evolution_speciation_cost(game, target_species_id);
}

ActionCode ua_speciation_check(const GameState *game, int target_species_id)
{
    if (!game) return ACTION_INVALID_TARGET;
    int slot = evolution_main_slot(game);
    if (slot < 0) return ACTION_INVALID_TARGET;
    return evolution_validate_speciation(game, slot, target_species_id);
}

/* v8 P0-17：本纪元的阶段深度上限。只转发，界面不重写 8/10/13。 */
int ua_era_stage_cap(const GameState *game)
{
    if (!game) return 0;
    return evolution_era_stage_cap(game);
}

int ua_main_stage(const GameState *game)
{
    if (!game) return 0;
    return evolution_main_stage(game);
}

/* 与 evolution_validate_speciation 里那条封顶检查逐字对应：
 * 该检查排在支线深度与前置突变之前，所以“check 失败 + 这里为真”时，
 * 唯一原因就是本纪元到顶。界面据此把「前置不足」改写成「本纪元封顶」。 */
bool ua_speciation_era_capped(const GameState *game, int target_species_id)
{
    if (!game || target_species_id < 0 || target_species_id >= SPECIES_COUNT) return false;
    return species_phase(target_species_id) > evolution_era_stage_cap(game);
}

const char *ua_speciation_requirement(int target_species_id, char *buf, int buf_size)
{
    if (target_species_id < 0 || target_species_id >= SPECIES_COUNT) {
        snprintf(buf, (size_t)buf_size, "无可用分化");
        return buf;
    }

    size_t used = 0;
    buf[0] = '\0';
    used += (size_t)snprintf(buf + used, (size_t)(buf_size - (int)used), "需要：");

    int need = 0;
    int muts[TRAIT_COUNT + 8];
    int n = species_required_mutations(target_species_id, muts, (int)(sizeof muts / sizeof muts[0]));
    for (int i = 0; i < n; ++i) {
        /* 用图鉴里的中文名：B 的规则表是英文名，直接显示会在一句中文里夹一个英文词 */
        const CodexEntry *entry = codex_entry(CODEX_MUTATION, muts[i]);
        const MutationDef *def = mutation_get(muts[i]);
        const char *name = entry ? entry->name : (def ? def->name : "未知突变");
        used += (size_t)snprintf(buf + used, (size_t)(buf_size - (int)used), "%s%s",
                                 need++ > 0 ? " + " : "", name);
    }

    int branch = -1, level = 0;
    if (species_requires_legacy(target_species_id, &branch, &level)) {
        static const char *branch_name[4] = { "代谢", "突变", "适应", "多样性" };
        const char *bn = (branch >= 0 && branch < 4) ? branch_name[branch] : "永久";
        used += (size_t)snprintf(buf + used, (size_t)(buf_size - (int)used), "%s%s Lv.%d",
                                 need++ > 0 ? " + " : "", bn, level);
    }

    if (need == 0) {
        snprintf(buf, (size_t)buf_size, "无前置条件");
    }
    return buf;
}

/* ================= B 侧：突变 ================= */

double ua_mutation_refresh_cost(const GameState *game)
{
    return evolution_mutation_refresh_cost(game);
}

double ua_mutation_atp_cost(const GameState *game, int mutation_id)
{
    /* 只转发。这条报价随“本纪元已买张数”变化，所以每次现算；
     * 一旦在 UI 侧缓存或自己乘 1.12^k，k 的口径调整（v19 D1 改成只数门票卡）
     * 就会静默错位 —— 上次属性卡涨价就是栽在这里。 */
    if (!game) return 0.0;
    return evolution_mutation_atp_cost(game, mutation_id);
}

const char *ua_mutation_name(int mutation_id)
{
    const CodexEntry *entry = codex_entry(CODEX_MUTATION, mutation_id);
    return entry ? entry->name : "未知突变";
}

/* 追加一小段文案；snprintf 返回的是"本该写多长"，必须夹回缓冲区真实长度。 */
static void text_append(char *buf, int size, size_t *used, const char *piece)
{
    if (!buf || size <= 1 || *used >= (size_t)size - 1) return;
    int n = snprintf(buf + *used, (size_t)size - *used, "%s", piece);
    if (n <= 0) return;
    if (*used + (size_t)n >= (size_t)size) {
        /* 空间不足被硬截断。snprintf 可能正好切在一个汉字中间，
         * 剩下的半个 UTF-8 序列会渲染成方块/乱码 —— 退到字符边界再收尾。 */
        size_t end = (size_t)size - 1;
        while (end > *used && ((unsigned char)buf[end - 1] & 0xC0u) == 0x80u) --end;
        buf[end] = '\0';
        *used = end;
        return;
    }
    *used += (size_t)n;
}

const char *ua_mutation_desc(int mutation_id, char *buf, int buf_size)
{
    const MutationDef *def = mutation_get(mutation_id);
    if (!buf || buf_size <= 0) return buf;
    buf[0] = '\0';
    if (!def) {
        snprintf(buf, (size_t)buf_size, "-");
        return buf;
    }

    /* 规则表的 description 是英文（"A stage-0 adaptation that improves light capture."），
     * 而且同一阶段的多条突变共用一句模板，既不是中文也没有区分度。
     * 这里直接按 MutationDef 的真实数值生成中文摘要：玩家看到的就是这一条到底加什么。 */
    size_t used = 0;
    char piece[64];
    snprintf(piece, sizeof(piece), "阶段 %d", def->min_phase);
    text_append(buf, buf_size, &used, piece);

    int shown = 0;
    const struct { double v; const char *label; } gains[5] = {
        { def->atp_bonus, "ATP" },
        { def->biomass_bonus, "生物量" },
        { def->dna_bonus, "DNA" },
        { def->cap_bonus, "上限" },
        { def->growth_bonus, "增速" },
    };
    /* v16 F3：id >= ROUND15_MUTATION_FIRST_ID 的突变在结算时统一乘
     * ROUND15_MUTATION_BONUS_SCALE（防 218 条新卡叠乘爆炸）。界面此前按账面值打印，
     * 玩家看到「ATP +15%」实际只有 5.25%——这里是玩家可见的假数字，必须按同一系数显示。
     * 抗性与理念不参与该缩放，维持原样。 */
    const double bonus_scale =
        mutation_id >= ROUND15_MUTATION_FIRST_ID ? ROUND15_MUTATION_BONUS_SCALE : 1.0;
    for (int i = 0; i < 5; ++i) {
        if (gains[i].v < 0.0005) continue;
        snprintf(piece, sizeof(piece), " · %s +%d%%", gains[i].label,
                 (int)(gains[i].v * bonus_scale * 100.0 + 0.5));
        text_append(buf, buf_size, &used, piece);
        ++shown;
    }

    /* 抗性加的是"环境等级"，不是百分比 */
    static const char *trait_zh[TRAIT_COUNT] = { "耐热", "耐寒", "耐暗", "耐氧", "耐毒" };
    for (int t = 0; t < TRAIT_COUNT; ++t) {
        if (def->trait_bonus[t] == 0) continue;
        snprintf(piece, sizeof(piece), " · %s%+d", trait_zh[t], def->trait_bonus[t]);
        text_append(buf, buf_size, &used, piece);
        ++shown;
    }

    double kb = evolution_mutation_knowledge_bonus(mutation_id);
    if (kb > 0.0005) {
        snprintf(piece, sizeof(piece), " · 理念 +%d%%", (int)(kb * 100.0 + 0.5));
        text_append(buf, buf_size, &used, piece);
        ++shown;
    }

    if (shown == 0) text_append(buf, buf_size, &used, " · 无产出加成");
    return buf;
}

bool ua_mutation_is_rare(int mutation_id)
{
    const MutationDef *def = mutation_get(mutation_id);
    return def && def->rarity >= 1;
}

/* 从某个物种沿主干往下走两步，拼成一行中文路线。突变预告与分化预告共用。 */
static void species_route_tail(int start, char *buf, int buf_size, size_t *used)
{
    int cur = start;
    int stage = species_phase(cur);
    for (int step = 0; step < 2; ++step) {
        int kids[SPECIES_COUNT];
        int kn = species_children(cur, kids, SPECIES_COUNT);
        int next = -1, best = -1;
        for (int k = 0; k < kn; ++k) {
            int st = species_phase(kids[k]);
            if (st <= stage) continue;
            if (next < 0 || st < best || (st == best && kids[k] < next)) {
                next = kids[k];
                best = st;
            }
        }
        if (next < 0) break;
        char piece[96];
        snprintf(piece, sizeof(piece), " → %s", ua_species_name(next));
        text_append(buf, buf_size, used, piece);
        cur = next;
        stage = best;
    }
}

const char *ua_species_route(int species_id, char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) return buf;
    buf[0] = '\0';
    if (species_id < 0 || species_id >= SPECIES_COUNT) {
        snprintf(buf, (size_t)buf_size, "无后续路线");
        return buf;
    }

    size_t used = 0;
    text_append(buf, buf_size, &used, ua_species_name(species_id));
    size_t before = used;
    species_route_tail(species_id, buf, buf_size, &used);
    if (used == before) text_append(buf, buf_size, &used, " · 已到末端");
    return buf;
}

/* 这条突变之后通向哪里。
 *
 * 玩家在三条候选里选一个，最想知道的是"我现在走的这条路后面长什么样"，
 * 而 MutationDef 只说自己加多少数值。所以这里把规则表倒着查一遍：
 *   突变 → 有哪些物种拿它当前置 → 从最近的那个物种沿主干往下走两步。
 * 只写 3 个节点，保证一行放得下；支线多的时候补一句数量。 */
const char *ua_mutation_route(int mutation_id, char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) return buf;
    buf[0] = '\0';
    if (mutation_id < 0) {
        snprintf(buf, (size_t)buf_size, "无后续路线");
        return buf;
    }

    int hits[SPECIES_COUNT];
    int hn = 0;
    for (int sid = 1; sid < SPECIES_COUNT; ++sid) {
        int reqs[TRAIT_COUNT + 8];
        int n = species_required_mutations(sid, reqs, (int)(sizeof reqs / sizeof reqs[0]));
        for (int k = 0; k < n; ++k) {
            if (reqs[k] == mutation_id) { hits[hn++] = sid; break; }
        }
    }

    if (hn == 0) {
        snprintf(buf, (size_t)buf_size, "纯数值强化 · 不单独解锁分化路线");
        return buf;
    }

    /* 按阶段升序：先解锁的那个物种才是"下一步"，插入排序（hn 很小） */
    for (int a = 1; a < hn; ++a) {
        int v = hits[a], b = a - 1;
        while (b >= 0 && (species_phase(hits[b]) > species_phase(v) ||
                          (species_phase(hits[b]) == species_phase(v) && hits[b] > v))) {
            hits[b + 1] = hits[b];
            --b;
        }
        hits[b + 1] = v;
    }

    size_t used = 0;
    char piece[96];
    /* 物种名必须走 ua_species_name（图鉴 204 条中文名），不能直接用
     * species_name —— B 的规则表里存的是 "Orbital Foundry" 这类英文原名。 */
    snprintf(piece, sizeof(piece), "解锁 %s", ua_species_name(hits[0]));
    text_append(buf, buf_size, &used, piece);

    /* 沿主干往下走两步：每步取"阶段最小且更晚"的子代，同阶段取 id 小的 */
    species_route_tail(hits[0], buf, buf_size, &used);

    if (hn > 1) {
        snprintf(piece, sizeof(piece), "  等 %d 条支线", hn);
        text_append(buf, buf_size, &used, piece);
    }
    return buf;
}

int ua_synergy_count(void)
{
    return evolution_synergy_count();
}

const char *ua_synergy_name(int index)
{
    const MutationSynergyDef *def = evolution_synergy_get(index);
    return def ? def->name : "未知共振";
}

const char *ua_synergy_desc(int index, char *buf, int buf_size)
{
    const MutationSynergyDef *def = evolution_synergy_get(index);
    if (!def) {
        snprintf(buf, (size_t)buf_size, "-");
        return buf;
    }
    snprintf(buf, (size_t)buf_size, "%s", def->description);
    return buf;
}

void ua_synergy_pair(int index, int out[2])
{
    if (!out) return;
    const MutationSynergyDef *def = evolution_synergy_get(index);
    out[0] = def ? def->mutation_a : -1;
    out[1] = def ? def->mutation_b : -1;
}

bool ua_synergy_active(const GameState *game, int species_slot, int index)
{
    return evolution_synergy_active(game, species_slot, index);
}

/* ================= B 侧：环境 ================= */

const char *ua_environment_name(int environment_id)
{
    return environment_name(environment_id);
}

const char *ua_environment_desc(int environment_id, char *buf, int buf_size)
{
    const char *desc = environment_description(environment_id);
    snprintf(buf, (size_t)buf_size, "%s", desc ? desc : "-");
    return buf;
}

int ua_environment_trait(int environment_id)
{
    return environment_damage_trait(environment_id);
}

bool ua_environment_is_crisis(int environment_id)
{
    return environment_is_crisis(environment_id);
}

bool ua_environment_is_neutral(int environment_id)
{
    /* 与 environment.c 的 neutral 标志同口径：常态海洋 + v27 的两个常态事件。 */
    return environment_id == ENV_NORMAL_OCEAN ||
           environment_id == ENV_STILL_WATER ||
           environment_id == ENV_SEASONAL_TURN;
}

int ua_environment_count(void)
{
    return ENV_COUNT;
}

double ua_environment_production_scale(int environment_id)
{
    return environment_production_scale(environment_id);
}

bool ua_environment_is_lockdown(int environment_id)
{
    return environment_production_scale(environment_id) < 0.999;
}

void ua_environment_timer(const GameState *game, double *remaining, double *total, bool *in_event)
{
    double rem = 0.0;
    double tot = 0.0;
    bool event = false;

    if (game) {
        int env = game->run.current_environment_id;
        if (env > ENV_NORMAL_OCEAN && env < ENV_COUNT) {
            /* 事件期：倒数是事件剩余；总量按基础时长 × 事件缩放。
               Adaptation 等级会再缩短时长，环的起点因此可能不满格 —— 这是真实值，
               不要为了"从满格开始"去猜。 */
            event = true;
            rem = game->run.environment_time_left;
            tot = environment_base_duration(env) * EVENT_DURATION_SCALE;
        } else {
            /* 常态海洋：倒数是距下一次事件。首轮用 FIRST_EVENT_DELAY，之后是
               EVENT_INTERVAL，两者相差一倍，靠剩余值是否超过常规间隔区分。 */
            rem = game->run.event_interval_left;
            tot = (rem > EVENT_INTERVAL) ? FIRST_EVENT_DELAY : EVENT_INTERVAL;
        }
    }

    if (rem < 0.0) rem = 0.0;
    if (tot < rem) tot = rem;
    if (tot <= 0.0) tot = 1.0;

    if (remaining) *remaining = rem;
    if (total) *total = tot;
    if (in_event) *in_event = event;
}

/* ================= B 侧：结算与永久强化 ================= */

double ua_crisis_pass_ratio(const GameState *game)
{
    return environment_crisis_pass_ratio(game);
}

double ua_crisis_threshold(const GameState *game)
{
    return environment_crisis_threshold(game);
}

double ua_crisis_lowest(const GameState *game)
{
    return environment_crisis_lowest(game);
}

bool ua_next_event_preview(const GameState *game, char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) {
        return false;
    }
    buf[0] = '\0';
    if (!game) {
        return false;
    }
    /* 只有常态期、且规则层真的抽到了下一个事件时才有“下一事件”可写。
     * 事件进行中 next_environment_id == -1，ENV_NORMAL_OCEAN 表示池子空了。 */
    if (game->run.current_environment_id != ENV_NORMAL_OCEAN) {
        return false;
    }
    int next = game->run.next_environment_id;
    if (next <= ENV_NORMAL_OCEAN || next >= ENV_COUNT) {
        return false;
    }
    if (!legacy_preview_enabled(&game->legacy)) {
        return false;
    }
    snprintf(buf, (size_t)buf_size, "%s", ua_environment_name(next));
    return true;
}

void ua_era_breakdown(const GameState *game, int out[5])
{
    out[0] = out[1] = out[2] = out[3] = out[4] = 0;
    if (!game) return;
    int stages = 0, mutations = 0, species = 0, crises = 0;
    prestige_run_stats(game, &stages, &mutations, &species, &crises);
    out[0] = stages;
    out[1] = mutations;
    out[2] = species;
    out[3] = crises;
    out[4] = prestige_biomass_milestone_level(game->run.max_biomass);
}

void ua_era_reward(const GameState *game, EraReward *out)
{
    if (!out) return;
    if (!game) {
        memset(out, 0, sizeof *out);
        return;
    }
    *out = prestige_preview_reward(game);
}

double ua_milestone_threshold(int level)
{
    return prestige_milestone_threshold(level);
}

void ua_ep_rule_text(int row, char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) {
        return;
    }
    buf[0] = '\0';
    switch (row) {
    case 0:
        snprintf(buf, (size_t)buf_size, "每阶段 %d EP", EP_PER_STAGE);
        break;
    case 1:
        snprintf(buf, (size_t)buf_size, "每 %d 个 1 EP，最多 %d",
                 EP_MUTATIONS_PER_POINT, EP_MUTATION_CAP);
        break;
    case 2:
        if (EP_SPECIES_PER_POINT <= 1) {
            snprintf(buf, (size_t)buf_size, "每个 1 EP");
        } else {
            snprintf(buf, (size_t)buf_size, "每 %d 个 1 EP", EP_SPECIES_PER_POINT);
        }
        break;
    case 3:
        snprintf(buf, (size_t)buf_size, "每类 %d EP，最多 %d 类",
                 EP_POINTS_PER_CRISIS, EP_CRISIS_CAP);
        break;
    case 4:
        snprintf(buf, (size_t)buf_size, "每档 1 EP");
        break;
    default:
        break;
    }
}

void ua_ep_formula_text(char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) {
        return;
    }
    buf[0] = '\0';

    char era[24], mut[40], spe[24], cri[40];
    if (EP_PER_STAGE == 1) {
        snprintf(era, sizeof(era), "E");
    } else {
        snprintf(era, sizeof(era), "%dE", EP_PER_STAGE);
    }
    if (EP_MUTATIONS_PER_POINT > 1) {
        snprintf(mut, sizeof(mut), "min(M/%d,%d)", EP_MUTATIONS_PER_POINT, EP_MUTATION_CAP);
    } else {
        snprintf(mut, sizeof(mut), "min(M,%d)", EP_MUTATION_CAP);
    }
    if (EP_SPECIES_PER_POINT > 1) {
        snprintf(spe, sizeof(spe), "S/%d", EP_SPECIES_PER_POINT);
    } else {
        snprintf(spe, sizeof(spe), "S");
    }
    if (EP_POINTS_PER_CRISIS == 1) {
        snprintf(cri, sizeof(cri), "min(C,%d)", EP_CRISIS_CAP);
    } else {
        snprintf(cri, sizeof(cri), "%d×min(C,%d)", EP_POINTS_PER_CRISIS, EP_CRISIS_CAP);
    }

    snprintf(buf, (size_t)buf_size, "%s + %s + %s + %s + B", era, mut, spe, cri);
}

int ua_milestone_level(const GameState *game)
{
    if (!game) return 0;
    return prestige_biomass_milestone_level(game->run.max_biomass);
}

int ua_milestone_count(void)
{
    return prestige_milestone_count();
}

const char *ua_legacy_name(int branch)
{
    switch (branch) {
    case LEGACY_METABOLISM:      return "Metabolism 代谢";
    case LEGACY_MUTATION:        return "Mutation 突变";
    case LEGACY_ADAPTATION:      return "Adaptation 适应";
    case LEGACY_DIVERSIFICATION: return "Diversification 多样性";
    default:                     return "未知路线";
    }
}

int ua_legacy_cost(int branch, int current_level)
{
    (void)branch;
    return legacy_upgrade_cost(current_level);
}

int ua_legacy_max_level(void)
{
    return LEGACY_MAX_LEVEL;
}

/* 永久树 8 级的效果文案。数值与 data/balance.h 的 LEGACY_* 常量一一对应；
 * 改平衡时只改 balance.h，文案在这里同步。 */
const char *ua_legacy_effect(const GameState *game, int branch, int level, char *buf, int buf_size)
{
    (void)game;
    static const char *table[4][8] = {
        { "基础 ATP 产出 ×1.08",
          "Biomass 产出 ×1.08",
          "新轮 +50 ATP，代谢升级从 Lv.1 起",
          "ATP / Biomass / DNA 产出再 ×1.12",
          "Biomass 产出再 ×1.05",
          "点击收益 ×1.5",
          "新轮 +100 Biomass",
          "全部产率 ×1.10" },
        { "突变所需 DNA -6%",
          "突变总折扣 -12%",
          "每次突变 3 个候选",
          "稀有突变权重提升",
          "关键突变保底 Biomass 40%",
          "—",
          "突变总折扣 -20%",
          "稀有突变权重 60" },
        { "环境负面差值减少 8%",
          "危机持续时间 ×0.85",
          "提前 20 秒预览下一事件",
          "正面环境收益 +15%",
          "每轮一次危机保护",
          "危机伤害 -15%",
          "正面事件持续 ×1.5",
          "危机伤害 -30%，护盾减伤 95%" },
        { "种群上限 ×1.10",
          "活跃物种槽 1 → 2",
          "不同生态标签协同",
          "分化成本 -15%",
          "活跃物种槽 2 → 3",
          "种群上限 ×1.15",
          "协同加成 ×1.15",
          "分化成本再 -10%" },
    };
    if (branch < 0 || branch > 3 || level < 1 || level > 8) {
        snprintf(buf, (size_t)buf_size, "-");
        return buf;
    }
    snprintf(buf, (size_t)buf_size, "%s", table[branch][level - 1]);
    return buf;
}

static Career *g_career;
void career_bind(Career *c) { g_career=c; }
bool career_species_known(const GameState *g,int id) {
    return id>=0 && id<MAX_SPECIES && ((g_career && g_career->species[id]) || (g && (g->legacy.codex_species[id] || g->run.discovered_species[id])));
}
bool career_mutation_known(const GameState *g,int id) {
    return id>=0 && id<MAX_MUTATIONS && ((g_career && g_career->mutations[id]) || (g && (g->legacy.codex_mutations[id] || g->run.discovered_mutations[id])));
}
/* Stable keys independent of display order and localized names. */
static int career_key(int index) {
    if(kAchievementTable[index].metric==ACH_M_TERMINAL)return 10000+kAchievementTable[index].target;
    switch(kAchievementTable[index].metric) {
    case ACH_M_DIVERGED:return 101;case ACH_M_SPECIES:return 102;case ACH_M_CRISES:return 103;
    case ACH_M_SLOTS:return 104;case ACH_M_STAGE:return 105;case ACH_M_ERA:return 106;
    case ACH_M_MUTATIONS:return 107;case ACH_M_RARE:return 108;case ACH_M_BUFFS:return 109;
    case ACH_M_INSIGHT:return 110;case ACH_M_LEGACY:return 111;case ACH_M_NORMAL_DONE:return 999;
    default:return -1;
    }
}

/* ================= B 侧：成就 ================= */

/* 文案与目标值都在 data/achievements.h。这里只做一件事：把只读的 GameState
 * 翻译成"当前进度"数值。所有取值都是纯查询 —— 不写回 GameState、不消耗随机数，
 * 跨槽最佳值与永久解锁单独存入 Career；规则存档的 achievement_flags 仍保留。 */

static int achievement_species(const GameState *game, int from)
{
    int n = 0;
    for (int i = from; i < SPECIES_COUNT; ++i)
        if (game->run.discovered_species[i] || game->legacy.codex_species[i]) ++n;
    return n;
}

static int achievement_mutations(const GameState *game)
{
    int n = 0;
    for (int i = 0; i < MUTATION_COUNT; ++i)
        if (game->run.discovered_mutations[i] || game->legacy.codex_mutations[i]) ++n;
    return n;
}

static int achievement_rare_mutations(const GameState *game)
{
    int n = 0;
    for (int i = 0; i < MUTATION_COUNT; ++i) {
        if (!game->run.discovered_mutations[i] && !game->legacy.codex_mutations[i]) continue;
        if (ua_mutation_is_rare(i)) ++n;
    }
    return n;
}

/* 危机按"种类"计，不按次数计：survived_crises 是逐类型台账。
 * 从 1 起跳过常态环境（id 0 不是危机），与 environment_is_crisis 的口径一致。 */
static int achievement_crises(const GameState *game)
{
    int n = 0;
    for (int i = 1; i < ENV_COUNT && i < MAX_ENVIRONMENTS; ++i)
        if (game->run.survived_crises[i]) ++n;
    return n;
}

static int achievement_legacy_total(const GameState *game)
{
    int sum = 0;
    for (int i = 0; i < 4; ++i) sum += game->legacy.levels[i];
    return sum;
}

/* self_index 只对 ACH_M_NORMAL_DONE 有意义：白金的判定要排除白金自身，
 * 否则"解锁其余全部"会变成自指。其余 metric 忽略这个参数。 */
static int achievement_metric_value(const GameState *game, AchievementMetric metric,
                                    int self_index)
{
    if (!game) return 0;

    switch (metric) {
    case ACH_M_DIVERGED:   return achievement_species(game, 1);
    case ACH_M_SPECIES:    return achievement_species(game, 0);
    case ACH_M_CRISES:     return achievement_crises(game);
    case ACH_M_SLOTS:      return game->run.active_species_count;
    case ACH_M_STAGE:      return ua_main_stage(game);
    case ACH_M_ERA:        return game->run.era;
    case ACH_M_MUTATIONS:  return achievement_mutations(game);
    case ACH_M_RARE:       return achievement_rare_mutations(game);
    case ACH_M_BUFFS:      return game->run.buff_collected;
    case ACH_M_INSIGHT:    return game->run.insight_levels;
    case ACH_M_LEGACY:     return achievement_legacy_total(game);
    case ACH_M_TERMINAL: {
        int id = kAchievementTable[self_index].target;
        return game->legacy.codex_species[id] || game->run.discovered_species[id];
    }
    case ACH_M_NORMAL_DONE: {
        int n = 0;
        for (int i = 0; i < ACHIEVEMENT_COUNT; ++i) {
            if (i == self_index || i == ACHIEVEMENT_PLATINUM_INDEX) continue;
            if (ua_achievement_unlocked(game, i)) ++n;
        }
        return n;
    }
    default:               return 0;
    }
}

int ua_achievement_count(void)
{
    return ACHIEVEMENT_COUNT;
}

const char *ua_achievement_name(int index)
{
    if (index < 0 || index >= ACHIEVEMENT_COUNT) return "-";
    return kAchievementTable[index].name;
}

const char *ua_achievement_desc(int index)
{
    if (index < 0 || index >= ACHIEVEMENT_COUNT) return "";
    return kAchievementTable[index].desc;
}

/* 目标值。两条 ACH_T_DYNAMIC 条目在这里才定型：
 *   抵达封顶 → 本纪元阶段上限（8/10/13 由 evolution_era_stage_cap 提供，
 *               UI 不写死数字，纪元推进后同一条成就的门槛自动跟着变）
 *   白金大神 → 除自己以外的条目数 */
int ua_achievement_target(const GameState *game, int index)
{
    if (index < 0 || index >= ACHIEVEMENT_COUNT) return 0;

    if (kAchievementTable[index].metric == ACH_M_TERMINAL) return 1;
    int target = kAchievementTable[index].target;
    if (target != ACH_T_DYNAMIC) return target;

    if (kAchievementTable[index].metric == ACH_M_STAGE) {
        int cap = ua_era_stage_cap(game);
        return cap > 0 ? cap : 1;
    }
    return ACHIEVEMENT_COUNT - 1;
}

/* 当前进度（已按目标夹紧，进度条不会画成 120%）。 */
int ua_achievement_progress(const GameState *game, int index)
{
    if (index < 0 || index >= ACHIEVEMENT_COUNT) return 0;

    int value = achievement_metric_value(game, kAchievementTable[index].metric, index);
    CareerEntry *e=g_career ? career_entry(g_career,career_key(index),false) : NULL;
    int goal=ua_achievement_target(game,index);
    if(e && e->unlocked)return goal;
    if(e && e->target>0) { int best=(int)((long long)e->progress*goal/e->target); if(best>value)value=best; }
    int target = ua_achievement_target(game, index);
    if (value < 0) value = 0;
    if (target > 0 && value > target) value = target;
    return value;
}

/* 达成与否完全由「进度 ≥ 目标」推出，不再单写一套条件，避免两处口径漂移。 */
bool ua_achievement_unlocked(const GameState *game, int index)
{
    if (!game || index < 0 || index >= ACHIEVEMENT_COUNT) return false;
    return ua_achievement_progress(game, index) >= ua_achievement_target(game, index);
}

bool career_observe(Career *c,const GameState *game) {
    Career old=*c; GameState view=*game;
    for(int i=0;i<MAX_SPECIES;i++) { c->species[i]|=game->legacy.codex_species[i]||game->run.discovered_species[i];view.legacy.codex_species[i]=c->species[i]; }
    for(int i=0;i<MAX_MUTATIONS;i++) { c->mutations[i]|=game->legacy.codex_mutations[i]||game->run.discovered_mutations[i];view.legacy.codex_mutations[i]=c->mutations[i]; }
    Career *prev=g_career;g_career=NULL;
    int done=0;
    for(int i=0;i<ACHIEVEMENT_COUNT;i++) {
        if(i==ACHIEVEMENT_PLATINUM_INDEX)continue;
        int v=ua_achievement_progress(&view,i), t=ua_achievement_target(&view,i);
        CareerEntry *e=career_entry(c,career_key(i),true);
        if(!e)continue;
        if((long long)v*e->target >= (long long)e->progress*t){e->progress=v;e->target=t;}
        if(v>=t)e->unlocked=1;
        if(e->unlocked)done++;
    }
    CareerEntry *pl=career_entry(c,career_key(ACHIEVEMENT_PLATINUM_INDEX),true);
    if(pl){pl->target=ACHIEVEMENT_COUNT-1;pl->progress=done;pl->unlocked=done==pl->target;}
    g_career=prev;
    return memcmp(&old,c,sizeof old)!=0;
}

/* ================= 字体字符集 ================= */

void ua_register_font_strings(void)
{
    char buf[192];
    for (int i = 0; i < SPECIES_COUNT; ++i) {
        ui_font_register(species_name(i));
        ui_font_register(species_description(i));
        ui_font_register(ua_ecology_name(i));
    }
    for (int i = 0; i < MUTATION_COUNT; ++i) {
        const MutationDef *def = mutation_get(i);
        if (def) {
            ui_font_register(def->name);
            ui_font_register(def->description);
        }
    }
    for (int i = 0; i < ENV_COUNT; ++i) {
        ui_font_register(environment_name(i));
        ui_font_register(environment_description(i));
    }
    for (int stage = 0; stage <= 11; ++stage) ui_font_register(ua_stage_name(stage));
    for (int i = 0; i < 4; ++i) {
        ui_font_register(ua_legacy_name(i));
        for (int l = 1; l <= 8; ++l) {
            ua_legacy_effect(NULL, i, l, buf, (int)sizeof(buf));
            ui_font_register(buf);
        }
    }
    for (int i = 0; i < ua_achievement_count(); ++i) {
        ui_font_register(ua_achievement_name(i));
        ui_font_register(ua_achievement_desc(i));
    }
}

