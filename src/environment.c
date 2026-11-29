/*
 * Member B · environment.c
 * 环境事件、适应度倍率、自然灾害与危机统计
 *
 * 数据来源：02-数据与计算规则 §7、§8.6
 * 本文件不包含 raylib.h。环境结果的写回统一走 environment_apply_step，
 * 避免 A 和 B 各自实现一遍危机判定与即时损失。
 */

#include "environment.h"
#include "evolution.h"
#include "legacy.h"
#include "balance.h"

#include <math.h>
#include <string.h>

#define TRAIT_NONE (-1)
#define TRAIT_HIGHEST (-2)

typedef struct {
    const char *name;
    const char *description;
    int trait;                 /* TRAIT_NONE、TRAIT_HIGHEST 或 EnvironmentTrait */
    int difficulty;
    double duration;           /* 0 表示常态，持续时间为事件间隔 */
    double damage_per_second;
    int min_stage;
    bool instant_loss;
    bool crisis;
    bool neutral;              /* v27：常态事件，不提供任何适应度加成 */
    double production_scale;   /* v27：方案 2a 的资源封锁系数，只压产出、不压伤害 */
} EnvironmentDef;

static const EnvironmentDef k_environments[ENV_COUNT] = {
    { "常态海洋", "稳定的水体，没有任何选择压力。",
      TRAIT_NONE, 0, 0.0, 0.0, 0, false, false, true, 1.0 },
    { "全球变暖", "温度上升，耐热物种维持产出。",
      TRAIT_HEAT, 2, 45.0, 0.0130, 0, false, true, false, 1.0 },
    { "全球变冷", "温度下降，耐寒物种维持产出。",
      TRAIT_COLD, 2, 45.0, 0.0122, 0, false, true, false, 1.0 },
    { "微光期", "光线衰减，光合谱系产出下降。",
      TRAIT_LOW_LIGHT, 2, 50.0, 0.0115, 0, false, true, false, 1.0 },
    { "氧气上升", "氧气涌入水体，有氧谱系受益。",
      TRAIT_OXYGEN, 1, 45.0, 0.0124, 0, false, true, false, 1.0 },
    { "毒素爆发", "毒素扩散，耐毒物种存活。",
      TRAIT_TOXIN, 2, 40.0, 0.0148, 0, false, true, false, 1.0 },
    /* v10 P0-23 配套：CRISIS_DAMAGE_MULTIPLIER=2.0，平方根后繁殖倍率从 ×4.2 降到 ×2.8，
     * Meteor 的 1.7%/s（实际 3.4%/s）让适应谱系也必死（60 种子 0% 通过）。
     * 降到 0.45%/s（实际 0.9%/s）后：适应良好（评分 ≥2）能顶住，未适应的仍被拖垮。 */
    { "陨石撞击", "天空燃烧，所有谱系同时损失种群。",
      TRAIT_HIGHEST, 3, 30.0, 0.0095, SPECIATION_METEOR_MIN_STAGE, true, true, false, 1.0 },
    /* 第四轮：正面 / 中性随机事件，damage = 0 且不计入危机统计 */
    { "养分上涌", "富养洋流在一段时间内滋养所有谱系。",
      TRAIT_NONE, 0, 40.0, 0.0, 0, false, false, false, 1.0 },
    { "热泉涌动", "热泉奖励已适应温暖的物种。",
      TRAIT_HEAT, 0, 35.0, 0.0, 0, false, false, false, 1.0 },
    { "孢子云", "漂流的基因库偏向耐毒谱系。",
      TRAIT_TOXIN, 0, 35.0, 0.0, 0, false, false, false, 1.0 },
    /* 第六轮：按特征维度区分的正面事件 */
    { "氧气脉冲", "氧气骤增，有氧谱系受益。",
      TRAIT_OXYGEN, 0, 40.0, 0.0, 0, false, false, false, 1.0 },
    { "寒流", "寒潮奖励适应低温的物种。",
      TRAIT_COLD, 0, 40.0, 0.0, 0, false, false, false, 1.0 },
    { "长夏", "持续高温重赏耐热专精。",
      TRAIT_HEAT, 0, 50.0, 0.0, 0, false, false, false, 1.0 },
    /* 第七轮：阶段 5 之后的工业污染危机
     * v10 收口：1.55% → 1.25%/s。纪元 2 的池只有 {6,13,14,15}，而 13 的通过率
     * 只有 32%，把纪元 2 的全清率压到 18% 以下（验收 18–45%）。 */
    { "工业雾霾", "膨胀的技术圈用颗粒物窒息水体。",
      TRAIT_TOXIN, 3, 45.0, 0.0125, 5, false, true, false, 1.0 },
    /* v10 P0-26：纪元 3 的新危机类型，此前从未在任何纪元出现 */
    /* v14 E13：0.70% → 1.50%/s。该类型 99.6% 通过，是唯一的“送分”危机；
     * 它不是 instant_loss，reserve_damage_scale 不生效，所以只能直接抬持续伤害。
     * 1.50% 与“毒素爆发”同级，45 s 累计 67%。 */
    { "酸雨沉降", "水体酸化，耐毒谱系在腐蚀中维持产出。",
      TRAIT_TOXIN, 2, 45.0, 0.0150, 0, false, true, false, 1.0 },
    { "辐射尘暴", "电离辐射穿透水体，只有最全面的适应能保全种群。",
      TRAIT_HIGHEST, 3, 30.0, 0.0160, 5, false, true, false, 1.0 },
    /* v10 收口：补到 11 类危机，单局覆盖才有机会达到 10 类 */
    { "海洋酸化", "碳酸盐饱和线下坠，钙化谱系在酸化水体中艰难维持。",
      TRAIT_TOXIN, 2, 45.0, 0.0105, 3, false, true, false, 1.0 },
    { "火山冬天", "火山灰遮蔽阳光，耐寒与低光适应的谱系才能延续。",
      TRAIT_COLD, 2, 45.0, 0.0115, 3, false, true, false, 1.0 },

    /* ---- v27：15 类新灾难，数值对齐既有 0.0095–0.0165/s、30–50 s ---- */
    { "紫外线暴增", "臭氧层变薄，紫外线直射表层水体。",
      TRAIT_LOW_LIGHT, 2, 40.0, 0.0138, 0, false, true, false, 1.0 },
    { "甲烷喷发", "海底甲烷大量释放，温室效应骤增。",
      TRAIT_HEAT, 2, 40.0, 0.0155, 0, false, true, false, 1.0 },
    { "冰暴", "气温骤降，海面快速结冰。",
      TRAIT_COLD, 3, 40.0, 0.0135, 5, false, true, false, 1.0 },
    { "藻华毒素", "藻类暴发释放毒素，水体缺氧。",
      TRAIT_TOXIN, 2, 45.0, 0.0135, 3, false, true, false, 1.0 },
    { "轨道尘埃", "轨道尘埃遮蔽阳光，所有谱系同时受压。",
      TRAIT_HIGHEST, 3, 35.0, 0.0155, 3, false, true, false, 1.0 },
    /* 方案 2a：资源封锁。伤害压到 0.25%/s 只用来保留“存活线”语义，
     * 真正的压力来自 production_scale；它只乘四类产出，不参与伤害公式。 */
    { "营养封锁", "关键养分被锁定，全谱系产出降至 55%。",
      TRAIT_NONE, 1, 60.0, 0.0105, 0, false, true, false, 0.55 },
    { "深海缺氧", "深层水体缺氧，低光与耐毒谱系更难维持。",
      TRAIT_LOW_LIGHT, 2, 50.0, 0.0045, 3, false, true, false, 0.65 },
    { "硅酸盐耗尽", "硅酸盐被耗尽，硅质与钙化谱系受挫。",
      TRAIT_TOXIN, 1, 45.0, 0.0040, 3, false, true, false, 0.70 },
    { "磁暴", "地磁暴扰动环境，只有全面适应者能稳住。",
      TRAIT_HIGHEST, 3, 35.0, 0.0140, 5, false, true, false, 1.0 },
    { "超级火山", "超级火山喷发，火山灰与高温同时降临。",
      TRAIT_HEAT, 3, 50.0, 0.0145, 5, false, true, false, 1.0 },
    { "红潮", "赤潮席卷浅海，毒素与缺氧叠加。",
      TRAIT_TOXIN, 2, 45.0, 0.0130, 3, false, true, false, 1.0 },
    { "干旱", "长期无雨，水体盐度与温度同时上升。",
      TRAIT_HEAT, 2, 45.0, 0.0125, 3, false, true, false, 1.0 },
    { "微塑料", "微塑料遍布水体，滤食谱系首当其冲。",
      TRAIT_TOXIN, 1, 50.0, 0.0115, 3, false, true, false, 1.0 },
    { "太阳耀斑", "太阳耀斑爆发，强辐射横扫整个生态系统。",
      TRAIT_HIGHEST, 3, 30.0, 0.0165, 5, false, true, false, 1.0 },
    { "永冻", "永冻线南移，海面长期封冻。",
      TRAIT_HIGHEST, 3, 60.0, 0.0165, 5, false, true, false, 1.0 },

    /* ---- v27：4 个正面事件 + 2 个常态 ---- */
    { "矿质雨", "富含矿物质的雨水滋养所有谱系。",
      TRAIT_NONE, 0, 45.0, 0.0, 0, false, false, false, 1.0 },
    { "暖流回归", "温暖洋流回归，耐热谱系产出提升。",
      TRAIT_HEAT, 0, 45.0, 0.0, 0, false, false, false, 1.0 },
    { "基因潮", "基因水平交流活跃，耐毒谱系受益。",
      TRAIT_TOXIN, 0, 40.0, 0.0, 0, false, false, false, 1.0 },
    { "恒星风", "恒星风带来能量，适应强者获得加成。",
      TRAIT_HIGHEST, 0, 45.0, 0.0, 0, false, false, false, 1.0 },
    { "静水期", "水体平静，没有额外选择压力。",
      TRAIT_NONE, 0, 45.0, 0.0, 0, false, false, true, 1.0 },
    { "季节更替", "季节平稳更替，生态系统按常态运转。",
      TRAIT_NONE, 0, 50.0, 0.0, 0, false, false, true, 1.0 },
};

static bool valid_environment(int environment_id)
{
    return environment_id >= 0 && environment_id < ENV_COUNT;
}

const char *environment_name(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].name : "Unknown";
}

const char *environment_description(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].description : "";
}

bool environment_is_crisis(int environment_id)
{
    return valid_environment(environment_id) && k_environments[environment_id].crisis;
}

double environment_base_duration(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].duration : 0.0;
}

int environment_damage_trait(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].trait : TRAIT_NONE;
}

int environment_difficulty(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].difficulty : 0;
}

double environment_damage_per_second(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].damage_per_second
                                             : 0.0;
}

double environment_production_scale(int environment_id)
{
    return valid_environment(environment_id) ? k_environments[environment_id].production_scale
                                             : 1.0;
}

static int species_event_score(const GameState *game, int species_slot, int environment_id)
{
    int trait = environment_damage_trait(environment_id);
    if (trait == TRAIT_NONE) {
        return 0;
    }
    if (trait == TRAIT_HIGHEST) {
        int best = 0;
        for (int t = 0; t < TRAIT_COUNT; ++t) {
            int value = evolution_slot_trait_total(game, species_slot, (EnvironmentTrait)t);
            if (value > best) {
                best = value;
            }
        }
        return best;
    }
    return evolution_slot_trait_total(game, species_slot, (EnvironmentTrait)trait);
}

static double raw_multiplier(int score, int difficulty)
{
    if (score >= difficulty + 1) {
        return 1.25;
    }
    if (score == difficulty) {
        return 1.10;
    }
    if (score == difficulty - 1) {
        return 0.85;
    }
    return 0.60;
}

double environment_multiplier_for_slot(const GameState *game, int species_slot)
{
    int environment_id = game->run.current_environment_id;
    if (!valid_environment(environment_id) || environment_id == ENV_NORMAL_OCEAN) {
        return 1.0;
    }
    if (k_environments[environment_id].neutral) {
        return 1.0;
    }
    double multiplier = raw_multiplier(species_event_score(game, species_slot, environment_id),
                                       environment_difficulty(environment_id));
    if (multiplier < 1.0) {
        multiplier = 1.0 - (1.0 - multiplier) * legacy_negative_multiplier_scale(&game->legacy);
        /* 第十一轮：危机期间再压低劣势方产率，让“事件中还靠复利上涨”不再无代价。
         * 只作用于被压制的一方（<1.0），适应良好的物种不受额外惩罚。 */
        if (environment_damage_per_second(environment_id) > 0.0) {
            multiplier *= CRISIS_EVENT_PRODUCTION_SCALE;
        }
    } else if (multiplier > 1.0) {
        multiplier = 1.0 + (multiplier - 1.0) * legacy_positive_multiplier_scale(&game->legacy);
    }
    /* v8 P0-16：Meteor 的威慑改为事件期间全面减产，而非一次性人口抽签 */
    if (environment_id == ENV_METEOR_IMPACT) {
        multiplier *= METEOR_PRODUCTION_SCALE;
    }
    return multiplier;
}

bool environment_preview_available(const GameState *game)
{
    return legacy_preview_enabled(&game->legacy) &&
           game->run.current_environment_id == ENV_NORMAL_OCEAN &&
           valid_environment(game->run.next_environment_id) &&
           game->run.event_interval_left <= ADAPTATION_PREVIEW_SECONDS;
}

static double main_lineage_population(const GameState *game)
{
    int slot = evolution_main_slot(game);
    return slot >= 0 ? game->run.active_species[slot].population : 0.0;
}

double environment_crisis_pass_ratio(const GameState *game)
{
    if (!game) {
        return CRISIS_PASS_RATIO_ERA1;
    }
    /* 第十二轮：通过线按纪元区分；v7：纪元 3 收紧到 0.80 */
    if (game->run.era <= 1) {
        return CRISIS_PASS_RATIO_ERA1;
    }
    if (game->run.era == 2) {
        return CRISIS_PASS_POPULATION_RATIO;
    }
    return CRISIS_PASS_RATIO_ERA3;
}

double environment_crisis_threshold(const GameState *game)
{
    if (!game) {
        return MIN_ACTIVE_POPULATION;
    }
    double threshold = game->run.crisis_start_population * environment_crisis_pass_ratio(game);
    return threshold > MIN_ACTIVE_POPULATION ? threshold : MIN_ACTIVE_POPULATION;
}

double environment_crisis_lowest(const GameState *game)
{
    if (!game) {
        return 0.0;
    }
    /* 第十一轮：判定口径改为“事件期间最低人口”，而不是结束瞬间的人口 */
    double lowest = game->run.crisis_min_population > 0.0
                        ? game->run.crisis_min_population
                        : game->run.crisis_start_population;
    double now = main_lineage_population(game);
    return now < lowest ? now : lowest;
}

/* 单个随机数抽取，排除上一个事件与阶段未解锁的事件。
 * 第三轮：危机轮转——优先抽取本纪元尚未通过的危机类型，
 * 避免同一类型反复出现导致危机种类 C 长期停在 5。
 * v9 P0-19：危机池按纪元轮换，全清率因此从 2% 回到可追求区间。
 * v27：每纪元从 9/9/10 类候选里抽 4 类——本局实际可抽的危机来自 run.crisis_selection
 * （environment_init_run 按 run 种子抽定，同一局固定、跨局不同）。 */
static int pick_next_environment(const GameState *game, int exclude_id, int pending_survived_id,
                                 unsigned int *rng_state)
{
    int candidates[ENV_COUNT];
    int count = 0;
    uint64_t crisis_mask = game->run.crisis_selection;
    int stage = evolution_main_stage(game);
    for (int id = 1; id < ENV_COUNT; ++id) {
        if (id == exclude_id) {
            continue;
        }
        if (k_environments[id].min_stage > stage) {
            continue;
        }
        if (k_environments[id].crisis && !(crisis_mask & (1ull << id))) {
            continue;
        }
        candidates[count++] = id;
    }
    if (count == 0) {
        return ENV_NORMAL_OCEAN;
    }
    int boons[ENV_COUNT];
    int boon_count = 0;
    int unpassed[ENV_COUNT];
    int unpassed_count = 0;
    for (int i = 0; i < count; ++i) {
        int id = candidates[i];
        if (!environment_is_crisis(id)) {
            boons[boon_count++] = id;
            continue;
        }
        if (game->run.survived_crises[id] || id == pending_survived_id) {
            continue;
        }
        unpassed[unpassed_count++] = id;
    }
    /* 约每 4 次事件插入一次正面事件；其余仍优先补齐未通过的危机类型，
     * 保证危机种类 C 与 EP 不被稀释。 */
    unsigned int roll = tof_rng_next(rng_state);
    if (boon_count > 0 && (roll % 4u) == 0u) {
        return boons[roll % (unsigned int)boon_count];
    }
    if (unpassed_count > 0) {
        return unpassed[roll % (unsigned int)unpassed_count];
    }
    /* v9 P0-19：本纪元的 4 类危机全部通过后不再重复抽同类危机。
     * 旧逻辑会一直从“全部候选”里重抽，单局危机次数被拉到 9–10 次，
     * 每次 50–70% 的通过率连乘后“全清”只剩 0.5–4%。 */
    if (boon_count > 0) {
        return boons[roll % (unsigned int)boon_count];
    }
    return ENV_NORMAL_OCEAN;
}

/* v10 P0-26：从本纪元 6 类候选池按 run 种子抽 ERA_CRISIS_PER_ERA 类。
 * 抽取结果存进 run.crisis_selection，同一局固定、跨局不同——
 * 26 类危机一局能见到 8–12 类，纪元 3 也有自己的新类型。 */
static void roll_crisis_selection(GameState *game)
{
    RunState *run = &game->run;
    uint64_t pool = era_crisis_pool(run->era);
    int pool_ids[64];
    int pool_count = 0;
    for (int id = 1; id < ENV_COUNT && id < 64; ++id) {
        if (pool & (1ull << id)) {
            pool_ids[pool_count++] = id;
        }
    }
    if (pool_count <= ERA_CRISIS_PER_ERA) {
        run->crisis_selection = pool;
        return;
    }
    uint64_t selection = 0ull;
    int chosen = 0;
    while (chosen < ERA_CRISIS_PER_ERA) {
        unsigned int roll = tof_rng_next(&run->rng_state);
        int pick = pool_ids[roll % (unsigned int)pool_count];
        if (!(selection & (1ull << pick))) {
            selection |= 1ull << pick;
            ++chosen;
        }
    }
    run->crisis_selection = selection;
}

void environment_init_run(GameState *game)
{
    RunState *run = &game->run;
    run->current_environment_id = ENV_NORMAL_OCEAN;
    run->environment_time_left = 0.0;
    run->event_interval_left = FIRST_EVENT_DELAY;
    run->crisis_start_population = 0.0;
    run->crisis_min_population = 0.0;
    run->adaptation_shield_active = false;
    run->adaptation_shield_used = false;
    run->crisis_selection = 0ull;
    run->crisis_seen = 0ull;
    roll_crisis_selection(game);
    run->next_environment_id = pick_next_environment(game, -1, -1, &run->rng_state);
}

EnvironmentStep environment_calculate_step(const GameState *game, double dt)
{
    EnvironmentStep step;
    memset(&step, 0, sizeof(step));
    step.ended_environment_id = -1;
    step.current_environment_id = game->run.current_environment_id;
    step.next_environment_id = game->run.next_environment_id;
    step.environment_time_left = game->run.environment_time_left;
    step.event_interval_left = game->run.event_interval_left;

    int current = game->run.current_environment_id;
    if (valid_environment(current) && current != ENV_NORMAL_OCEAN) {
        double remaining = game->run.environment_time_left - dt;
        if (remaining <= 0.0) {
            step.event_ended = true;
            step.ended_environment_id = current;
            if (environment_is_crisis(current)) {
                /* 通过线与判定口径都走下面的导出函数：界面显示的就是这里判的，
                 * 两边不再各写一遍 0.78 / 0.74 / 0.80。 */
                double threshold = environment_crisis_threshold(game);
                double lowest = environment_crisis_lowest(game);
                step.crisis_lowest_population = lowest;
                step.crisis_survived = lowest >= threshold;
            }
            step.current_environment_id = ENV_NORMAL_OCEAN;
            step.environment_time_left = 0.0;
            step.event_interval_left = EVENT_INTERVAL;
            /* 下一事件只在 environment_apply_step 抽取一次，避免算两次、写一次 */
            step.next_environment_id = game->run.next_environment_id;
        } else {
            step.environment_time_left = remaining;
            if (environment_is_crisis(current) && legacy_shield_available(&game->legacy) &&
                !game->run.adaptation_shield_used && game->run.crisis_start_population > 0.0 &&
                main_lineage_population(game) <= game->run.crisis_start_population *
                                                    CRISIS_SHIELD_POPULATION_RATIO) {
                step.adaptation_shield_triggered = true;
            }
        }
        return step;
    }

    double remaining = game->run.event_interval_left - dt;
    bool has_next = valid_environment(game->run.next_environment_id) &&
                    game->run.next_environment_id != ENV_NORMAL_OCEAN;
    if (remaining <= 0.0 && has_next) {
        int started = game->run.next_environment_id;
        step.event_started = true;
        step.current_environment_id = started;
        double duration_scale = EVENT_DURATION_SCALE;
        if (!environment_is_crisis(started)) {
            duration_scale *= legacy_positive_duration_scale(&game->legacy);
        }
        step.environment_time_left = environment_base_duration(started) *
                                     legacy_environment_duration_scale(&game->legacy) *
                                     duration_scale;
        step.event_interval_left = 0.0;
        step.next_environment_id = -1;
        if (k_environments[started].instant_loss) {
            /* 第十一轮：一次性损失随阶段放大（0.35 + 0.05×stage），应急储备按级减免 */
            int stage = evolution_main_stage(game);
            double ratio = METEOR_INSTANT_LOSS_RATIO + INSTANT_LOSS_STAGE_SCALE * (double)stage;
            if (ratio > INSTANT_LOSS_MAX) {
                ratio = INSTANT_LOSS_MAX;
            }
            double reserve_scale = reserve_damage_scale(game->run.reserve_levels);
            step.instant_population_loss_ratio = ratio * reserve_scale;
        }
    } else {
        step.event_interval_left = remaining > 0.0 ? remaining : 0.0;
    }
    return step;
}

void environment_apply_step(GameState *game, const EnvironmentStep *step)
{
    RunState *run = &game->run;

    if (step->event_ended) {
        int ended = step->ended_environment_id;
        if (step->crisis_survived && valid_environment(ended) && ended < MAX_ENVIRONMENTS) {
            run->survived_crises[ended] = true;
        }
        if (run->adaptation_shield_active) {
            run->adaptation_shield_active = false;
        }
        run->current_environment_id = ENV_NORMAL_OCEAN;
        run->environment_time_left = 0.0;
        run->event_interval_left = EVENT_INTERVAL;
        run->crisis_min_population = 0.0;
        run->next_environment_id = pick_next_environment(game, ended, -1, &run->rng_state);
    } else if (step->event_started) {
        int started = step->current_environment_id;
        run->crisis_start_population = main_lineage_population(game);
        run->current_environment_id = started;
        run->environment_time_left = step->environment_time_left;
        run->event_interval_left = 0.0;
        run->next_environment_id = -1;
        /* v10 P0-26：逐类型台账——每种危机一条记录，重复事件不再放大样本数 */
        if (environment_is_crisis(started) && started < 64) {
            run->crisis_seen |= 1ull << started;
        }
        if (step->instant_population_loss_ratio > 0.0) {
            for (int i = 0; i < run->active_species_count && i < MAX_ACTIVE_SPECIES; ++i) {
                double population = run->active_species[i].population *
                                    (1.0 - step->instant_population_loss_ratio);
                if (population < MIN_ACTIVE_POPULATION) {
                    population = MIN_ACTIVE_POPULATION;
                }
                run->active_species[i].population = population;
            }
        }
        /* 最低人口从即时损失后的值开始记录。
         * 第十五轮修复（v7 P0-1）：一次性损失型危机（Meteor）的判定基准
         * 也改为“损失后的人口”，否则阶段 ≥6 时 0.35+0.05×stage 的损失
         * 会让“最低人口 ≥ 起始×0.70”恒不成立，事件数学上不可通过。 */
        double baseline = main_lineage_population(game);
        run->crisis_min_population = baseline;
        if (step->instant_population_loss_ratio > 0.0) {
            run->crisis_start_population = baseline;
        }
    } else {
        run->environment_time_left = step->environment_time_left;
        run->event_interval_left = step->event_interval_left;
        /* 第十一轮：事件期间逐帧记录最低人口，作为危机判定依据 */
        if (valid_environment(run->current_environment_id) &&
            run->current_environment_id != ENV_NORMAL_OCEAN) {
            double now = main_lineage_population(game);
            if (run->crisis_min_population <= 0.0 || now < run->crisis_min_population) {
                run->crisis_min_population = now;
            }
        }
    }

    if (step->adaptation_shield_triggered) {
        run->adaptation_shield_active = true;
        run->adaptation_shield_used = true;
    }
}
