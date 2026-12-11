/*
 * Member B · species.c
 * 物种数据表、阶段、适应特征与分化前置条件
 *
 * 数据来源：02-数据与计算规则 §5.3、§5.4、§7.1
 * 本文件只提供数据与查询，不做资源结算，也不包含 raylib.h。
 */

#include "evolution.h"
#include "balance.h"

typedef struct {
    int target;
    int parents[3];      /* -1 结束 */
    int required[4];     /* 必须已拥有的突变，-1 结束 */
    int req_branch;      /* 需要的永久路线，-1 表示无 */
    int req_level;
} SpeciationRule;

static const SpeciesDef k_species[SPECIES_COUNT] = {
    { "原始细胞", "一层膜包住的最初细胞，是所有谱系的起点。",
      0, ECO_PRIMITIVE, 0.80, 0.25, 0.08, 0.0, 0.010, 80.0, 0.0,
      { 0, 0, 0, 0, 0 } },
    { "蓝细菌", "靠光生存，弱光下更强，高温下脆弱。",
      1, ECO_PHOTOSYNTHETIC, 1.30, 0.38, 0.10, 0.0, 0.012, 160.0, 40.0,
      { 1, 0, -1, 0, 0 } },
    { "化能细菌", "以化学梯度为食，耐毒也耐黑暗。",
      1, ECO_CHEMOSYNTHETIC, 1.10, 0.48, 0.10, 0.0, 0.011, 150.0, 55.0,
      { 1, 0, 2, 0, 1 } },
    { "藻类真核生物", "有细胞核与线粒体的光合真核生物。",
      2, ECO_PHOTOSYNTHETIC, 2.00, 0.72, 0.16, 0.0, 0.013, 260.0, 350.0,
      { 0, 0, -1, 1, 0 } },
    { "原生捕食者", "捕食其他细胞，在富氧水中繁盛。",
      2, ECO_HETEROTROPHIC, 1.75, 0.68, 0.20, 0.0, 0.014, 240.0, 350.0,
      { 0, 0, 0, 2, 0 } },
};

/* 物种基石：让每条谱系有独立的成长手感，全部为只读加成 */
static const SpeciesKeystone k_keystones[SPECIES_COUNT] = {
    { "原初火花", "最初的细胞分裂得比任何生命都快。",
      0.0, 0.0, 0.0, 0.0, KEYSTONE_PROTOCELL_GROWTH, 0.0, 0.0, 0.0 },
    { "采光者", "微光期获得额外产出。",
      0.0, 0.0, 0.0, 0.0, 0.0, KEYSTONE_CYANO_LOW_LIGHT, 0.0, 0.0 },
    { "热泉专精", "毒素爆发时获得额外产出。",
      0.0, 0.0, 0.0, 0.0, 0.0, 0.0, KEYSTONE_CHEMO_TOXIN, 0.0 },
    { "真核核心", "区室化的细胞提升 ATP 产出。",
      KEYSTONE_ALGAL_ATP, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 },
    { "捕食者之锋", "快速复制带来更多 DNA。",
      0.0, 0.0, KEYSTONE_PROTOZOAN_DNA, 0.0, 0.0, 0.0, 0.0, 0.0 },
};

/* 第九轮：子升级（科技分层）。阶段 >= 6 的物种各有 3 层命名升级，
 * 第十轮：乘数统一为 ×1.35，逐层成本 ×3，使乘算总额停在 ×2.5 量级。 */
static const SubUpgradeDef k_sub_upgrades[] = {
    { "农业", "耕作让心智得以思考。",
      SPECIES_SAPIENT_LIFE, 0, 1.35, 300.0 },
    { "文字", "思想比思考者活得更久。",
      SPECIES_SAPIENT_LIFE, 1, 1.35, 300.0 },
    { "哲学", "追问为什么，让怎么做更深入。",
      SPECIES_SAPIENT_LIFE, 2, 1.35, 300.0 },
    { "蒸汽动力", "引擎让每一双手都成倍增益。",
      SPECIES_TECHNOSPHERE, 0, 1.35, 600.0 },
    { "电力", "能量流向每一个过程。",
      SPECIES_TECHNOSPHERE, 1, 1.35, 600.0 },
    { "计算", "计算成为一种公共设施。",
      SPECIES_TECHNOSPHERE, 2, 1.35, 600.0 },
    { "印刷术", "知识比细胞复制得更快。",
      SPECIES_CIVILIZATION, 0, 1.35, 1200.0 },
    { "科学方法", "发现成为一套系统。",
      SPECIES_CIVILIZATION, 1, 1.35, 1200.0 },
    { "大众传媒", "一个信号抵达每一颗心智。",
      SPECIES_CIVILIZATION, 2, 1.35, 1200.0 },
    { "互联网", "每一颗心智接入同一张网。",
      SPECIES_SPACE_AGE, 0, 1.35, 2400.0 },
    { "自动化", "机器运转世界这台机器。",
      SPECIES_SPACE_AGE, 1, 1.35, 2400.0 },
    { "聚变动力", "把恒星之火装进工业。",
      SPECIES_SPACE_AGE, 2, 1.35, 2400.0 },
    { "纳米技术", "物质本身成为工具。",
      SPECIES_SINGULARITY, 0, 1.35, 4800.0 },
    { "量子计算", "思维跑得比化学更快。",
      SPECIES_SINGULARITY, 1, 1.35, 4800.0 },
    { "自我复制", "增长为自己的加速做设计。",
      SPECIES_SINGULARITY, 2, 1.35, 4800.0 },
    { "恒星工程", "恒星成为过程的组件。",
      SPECIES_TRANSCENDENCE, 0, 1.35, 9600.0 },
    { "星系网络", "每颗恒星都承载同一心智的节点。",
      SPECIES_TRANSCENDENCE, 1, 1.35, 9600.0 },
    { "欧米伽点", "过程本身成为目的。",
      SPECIES_TRANSCENDENCE, 2, 1.35, 9600.0 },
    /* 第十三轮：两条阶段 6/9 侧支各有 3 层 */
    { "Division of Labour", "Each caste perfects one task.",
      SPECIES_HIVE_POLITY, 0, 1.35, 300.0 },
    { "Distributed Ledger", "The hive remembers everything at once.",
      SPECIES_HIVE_POLITY, 1, 1.35, 300.0 },
    { "Global Brain", "The polity thinks as a single mind.",
      SPECIES_HIVE_POLITY, 2, 1.35, 300.0 },
    { "Orbital Yards", "Habitats build habitats.",
      SPECIES_ORBITAL_SWARM, 0, 1.35, 2400.0 },
    { "Asteroid Mining", "Every rock becomes feedstock.",
      SPECIES_ORBITAL_SWARM, 1, 1.35, 2400.0 },
    { "Stellar Logistics", "Supplies cross the system on schedule.",
      SPECIES_ORBITAL_SWARM, 2, 1.35, 2400.0 },
    /* 第十四轮：阶段 12/13 主线各 3 层 */
    { "Noetic Commons", "Shared concepts lift the whole field.",
      SPECIES_NOETIC_FIELD, 0, 1.35, 19200.0 },
    { "Concept Weaving", "Ideas recombine faster than matter.",
      SPECIES_NOETIC_FIELD, 1, 1.35, 19200.0 },
    { "Omega Library", "Every thought is kept and reused.",
      SPECIES_NOETIC_FIELD, 2, 1.35, 19200.0 },
    { "Cosmic Threads", "The weave reaches across the sky.",
      SPECIES_COSMIC_WEAVE, 0, 1.35, 38400.0 },
    { "Entropy Gardens", "Decay itself becomes a resource.",
      SPECIES_COSMIC_WEAVE, 1, 1.35, 38400.0 },
    { "Final Weave", "The process and the cosmos act as one.",
      SPECIES_COSMIC_WEAVE, 2, 1.35, 38400.0 },
};

#define SUB_UPGRADE_COUNT ((int)(sizeof(k_sub_upgrades) / sizeof(k_sub_upgrades[0])))

/* v9 P0-18：主线后继表。
 * 第十六轮之前，规则层的“关键突变保底”用“子物种里 ID 最小的那个”当主线代理。
 * 内容扩容后超越（19）的子物种里，量子生物圈（42）的 ID 小于无生命场（44），
 * 于是阶段 11 的保底位一直在推量子认知，而无生命场真正的门槛（宇宙觉知）
 * 只能靠随机候选池抽到，1000 局里仅 4 局抵达。这里把主线写成显式数据：
 * 保底、演示策略、文档都读同一张表，不再依赖 ID 顺序这一隐式约定。 */
typedef struct {
    int from;
    int to;
} MainLineageEdge;

static const MainLineageEdge k_main_lineage[] = {
    { SPECIES_PROTOCELL, SPECIES_CYANOBACTERIUM },
    { SPECIES_CYANOBACTERIUM, SPECIES_ALGAL_EUKARYOTE },
    { -1, -1 },
};

static const SpeciationRule k_speciation_rules[] = {
    { SPECIES_CYANOBACTERIUM,
      { SPECIES_PROTOCELL, -1, -1 },
      { MUTATION_PHOTOSYNTHESIS, -1 },
      -1, 0 },
    { SPECIES_CHEMOLITHOTROPH,
      { SPECIES_PROTOCELL, -1, -1 },
      { MUTATION_CHEMOSYNTHESIS, -1 },
      -1, 0 },
    { SPECIES_ALGAL_EUKARYOTE,
      { SPECIES_CYANOBACTERIUM, -1, -1 },
      { MUTATION_NUCLEUS, MUTATION_PHOTOSYNTHESIS, -1 },
      -1, 0 },
    { SPECIES_PROTOZOAN,
      { SPECIES_CHEMOLITHOTROPH, -1, -1 },
      { MUTATION_NUCLEUS, MUTATION_MITOCHONDRIA, -1 },
      -1, 0 },
    { -1, { -1, -1, -1 }, { -1, -1, -1, -1 }, -1, 0 },
};

static const SpeciationRule *find_rule(int target_species_id)
{
    for (int i = 0; k_speciation_rules[i].target >= 0; ++i) {
        if (k_speciation_rules[i].target == target_species_id) {
            return &k_speciation_rules[i];
        }
    }
    return 0;
}

static bool valid_species(int species_id)
{
    return species_id >= 0 && species_id < SPECIES_COUNT;
}

const SpeciesDef *species_get(int species_id)
{
    return valid_species(species_id) ? &k_species[species_id] : 0;
}

const char *species_name(int species_id)
{
    const SpeciesDef *def = species_get(species_id);
    return def ? def->name : "Unknown";
}

const char *species_description(int species_id)
{
    const SpeciesDef *def = species_get(species_id);
    return def ? def->description : "";
}

int species_phase(int species_id)
{
    const SpeciesDef *def = species_get(species_id);
    return def ? def->phase : 0;
}

EcologyTag species_ecology(int species_id)
{
    const SpeciesDef *def = species_get(species_id);
    return def ? def->ecology : ECO_PRIMITIVE;
}

int species_base_trait(int species_id, EnvironmentTrait trait)
{
    const SpeciesDef *def = species_get(species_id);
    if (!def || trait < 0 || trait >= TRAIT_COUNT) {
        return 0;
    }
    return def->traits[trait];
}

double species_base_speciation_cost(int species_id)
{
    const SpeciesDef *def = species_get(species_id);
    if (!def) {
        return 0.0;
    }
    double cost = def->base_speciation_cost;
    if (species_id >= SPECIES_DIFFERENTIATED_TISSUE) {
        cost *= EXPANSION_SPECIATION_COST_SCALE;
    }
    return cost;
}

const SpeciesKeystone *species_keystone(int species_id)
{
    return valid_species(species_id) ? &k_keystones[species_id] : 0;
}

/* v14 E9/E10：主线节点判定。支线（含 v14 新增的 5 张方向卡与 2 个深层物种）
 * 需要付 1.25 倍门票，并且基石/共振乘算减半——支线是额外收益，不能比主线更划算。 */
bool species_is_mainline(int species_id)
{
    if (species_id == SPECIES_PROTOCELL) {
        return true;
    }
    for (int i = 0; k_main_lineage[i].from >= 0; ++i) {
        if (k_main_lineage[i].to == species_id) {
            return true;
        }
    }
    return false;
}

/* v14 W5：一次分化固定给“3 张方向卡 + 1 张主链保底”。
 * 主链后继永远第一张（必然可达）；方向卡从同阶段的支线候选里按
 * (父节点 + 纪元×3) 轮转取 3 张，保证不同纪元看到不同组合、跨纪元能集齐图鉴。
 * 非主谱系槽位没有“主链保底”，退回全部直接子代，避免把侧支关死。 */
int evolution_speciation_offers(const GameState *game, int species_slot, int *out_ids, int max_ids)
{
    if (!game || !out_ids || max_ids <= 0) return 0;
    if (species_slot < 0 || species_slot >= game->run.active_species_count) return 0;
    const SpeciesState *slot = &game->run.active_species[species_slot];
    int parent = slot->species_id;
    int main_child = species_main_child(parent);
    int phase = main_child >= 0 ? species_phase(main_child) : -1;

    if (!slot->is_main_lineage || main_child < 0 || phase < BRANCH_SPECIATION_MIN_PHASE) {
        return species_children(parent, out_ids, max_ids);
    }

    /* 方向池 = 与主链后继同阶段、但不是主链后继本身的全部可达目标：
     * 直接子代（含 5 张 v14 方向卡）加上同阶段支线候选（v10 的侧支入口）。 */
    int pool[SPECIES_COUNT];
    int count = 0;
    int children[SPECIES_COUNT];
    int cn = species_children(parent, children, SPECIES_COUNT);
    for (int i = 0; i < cn; ++i) {
        if (children[i] == main_child) continue;
        if (species_phase(children[i]) != phase) continue;
        pool[count++] = children[i];
    }
    int branches[SPECIES_COUNT];
    int bn = species_branch_candidates(parent, branches, SPECIES_COUNT);
    for (int i = 0; i < bn && count < SPECIES_COUNT; ++i) {
        if (branches[i] == main_child || species_phase(branches[i]) != phase) continue;
        bool dup = false;
        for (int k = 0; k < count; ++k) {
            if (pool[k] == branches[i]) { dup = true; break; }
        }
        if (!dup) pool[count++] = branches[i];
    }

    /* v19 D6：方向池「未发现优先」——覆盖率只有 45/264 的直接原因是方向卡总是
     * 从同一批已发现物种里挑。排序键最前加“未发现”，其余（阶段、轮转位移）不动。 */
    int ordered[SPECIES_COUNT];
    int ordered_n = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < count; ++i) {
            int id = pool[(game->run.era * 3 + parent + i) % count];
            bool seen = game->run.discovered_species[id] || game->legacy.codex_species[id];
            if ((pass == 0) == seen) {
                ordered[ordered_n++] = id;
            }
        }
    }
    int total = 0;
    out_ids[total++] = main_child;
    for (int i = 0; i < ordered_n && total < max_ids && total < 4; ++i) {
        out_ids[total++] = ordered[i];
    }
    return total;
}

int species_main_child(int species_id)
{
    for (int i = 0; k_main_lineage[i].from >= 0; ++i) {
        if (k_main_lineage[i].from == species_id) {
            return k_main_lineage[i].to;
        }
    }
    return -1;
}

/* v10 P1-11：主谱系阶段 ≥6 时的“2 选 1”支线候选。
 * 候选 = 与主线后继同阶段、自身不是主线节点（无主线后继）、
 * 也不在 parent 规则表子列表里的物种。只挑表里已有的物种，不改生态位数值；
 * 突变前置、永久强化需求与门票照常检查。按 ID 升序，确定性、可复现。 */
int species_branch_candidates(int parent_id, int *out_ids, int max_ids)
{
    int child = species_main_child(parent_id);
    if (child < 0) {
        return 0;
    }
    int phase = species_phase(child);
    if (phase < BRANCH_SPECIATION_MIN_PHASE) {
        return 0;
    }
    int children[MAX_SPECIES];
    int child_count = species_children(parent_id, children, MAX_SPECIES);
    int count = 0;
    for (int id = 1; id < SPECIES_COUNT && count < max_ids; ++id) {
        if (id == child || species_phase(id) != phase) {
            continue;
        }
        if (species_main_child(id) >= 0) {
            continue; /* 主线节点自身不作为支线候选 */
        }
        bool existing = false;
        for (int i = 0; i < child_count; ++i) {
            if (children[i] == id) {
                existing = true;
                break;
            }
        }
        if (existing) {
            continue;
        }
        if (out_ids) {
            out_ids[count] = id;
        }
        ++count;
    }
    return count;
}

int species_children(int parent_id, int *out_ids, int max_ids)
{
    int count = 0;
    for (int i = 0; k_speciation_rules[i].target >= 0; ++i) {
        const SpeciationRule *rule = &k_speciation_rules[i];
        for (int p = 0; p < 3 && rule->parents[p] >= 0; ++p) {
            if (rule->parents[p] == parent_id) {
                if (out_ids && count < max_ids) {
                    out_ids[count] = rule->target;
                }
                ++count;
                break;
            }
        }
    }
    /* v9 P1-11：侧支终点回主线。15/14 轮扩出来的 140+ 个侧支物种都是叶子，
     * 一旦主槽分化进去就永远停在这个阶段（60 分钟回归里“阶段 0 卡死”就是这样来的）。
     * 没有任何子物种的物种，允许沿主线再上一个阶段，避免把玩家关进死胡同。 */
    return count;
}

/* v14：支线离主链的层数（主线节点深度记 0）。用于把“方向卡”次数限制在
 * 每局 4–7 次：两个支线槽位 × 4 层封顶，实测落在 5–6 次。
 * 支线是额外收益，追平主线会让单局物种数失控（实测中位 21）。 */
static bool species_on_main_chain(int species_id)
{
    int cur = SPECIES_PROTOCELL;
    for (int i = 0; i < 32 && cur >= 0; ++i) {
        if (cur == species_id) {
            return true;
        }
        cur = species_main_child(cur);
    }
    return false;
}

int species_branch_depth(int species_id)
{
    int depth = 0;
    int cur = species_id;
    for (int guard = 0; guard < 16; ++guard) {
        const SpeciationRule *rule = find_rule(cur);
        if (!rule || rule->parents[0] < 0) {
            break;
        }
        int parent = rule->parents[0];
        ++depth;
        if (species_on_main_chain(parent)) {
            break;
        }
        cur = parent;
    }
    return depth;
}

bool species_has_parent(int target_species_id, int parent_id)
{
    const SpeciationRule *rule = find_rule(target_species_id);
    if (!rule) {
        return false;
    }
    for (int p = 0; p < 3 && rule->parents[p] >= 0; ++p) {
        if (rule->parents[p] == parent_id) {
            return true;
        }
    }
    return false;
}

int species_required_mutations(int target_species_id, int *out_ids, int max_ids)
{
    const SpeciationRule *rule = find_rule(target_species_id);
    int count = 0;
    if (!rule) {
        return 0;
    }
    for (int i = 0; i < 4 && rule->required[i] >= 0; ++i) {
        if (out_ids && count < max_ids) {
            out_ids[count] = rule->required[i];
        }
        ++count;
    }
    return count;
}

bool species_requires_legacy(int target_species_id, int *branch, int *level)
{
    const SpeciationRule *rule = find_rule(target_species_id);
    if (!rule || rule->req_branch < 0) {
        return false;
    }
    if (branch) {
        *branch = rule->req_branch;
    }
    if (level) {
        *level = rule->req_level;
    }
    return true;
}

int species_min_child_cost(int parent_id)
{
    int ids[SPECIES_COUNT];
    int count = species_children(parent_id, ids, SPECIES_COUNT);
    double best = -1.0;
    for (int i = 0; i < count; ++i) {
        double cost = species_base_speciation_cost(ids[i]);
        if (best < 0.0 || cost < best) {
            best = cost;
        }
    }
    return best < 0.0 ? 0 : (int)best;
}

/* ---------------- 第九轮：子升级数据访问 ---------------- */

int evolution_sub_upgrade_count(void)
{
    return SUB_UPGRADE_COUNT;
}

const SubUpgradeDef *evolution_sub_upgrade_get(int index)
{
    return index >= 0 && index < SUB_UPGRADE_COUNT ? &k_sub_upgrades[index] : 0;
}
