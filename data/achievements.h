/*
 * achievements.h —— 成就表（内容数据，与 balance.h 同层）
 *
 * 为什么放在 data/：
 *   成就的「名字 / 描述 / 目标值」是内容，不是布局也不是规则公式。
 *   放在这里，新增一条成就只需要改这张表 + 一个 metric 枚举值，
 *   不用在图鉴、情报、提示三处各改一遍文案。
 *
 * 边界：
 *   本表只描述"要达到什么"，不含任何 GameState 写入。
 *   metric 的取值由 ui_adapter.c 的 ua_achievement_value() 从只读 GameState
 *   实时派生，因此成就天然不落盘、不占存档字段，换档会重新判定。
 *   achievement_flags（LegacyState）保持保留位状态，规则层与 UI 都不写它。
 */
#ifndef ACHIEVEMENTS_H
#define ACHIEVEMENTS_H

#include "game_types.h"

/* 判定口径。每一项对应 ua_achievement_value() 里的一个纯查询。 */
typedef enum {
    ACH_M_DIVERGED = 0,   /* 已发现的非初始物种数（"分化过没有"） */
    ACH_M_SPECIES,        /* 已发现物种总数，含原始细胞，与图鉴 "已发现 x / 186" 同口径 */
    ACH_M_CRISES,         /* 渡过过的危机种类数 */
    ACH_M_SLOTS,          /* 当前活跃物种数 */
    ACH_M_STAGE,          /* 主谱系所处阶段 */
    ACH_M_ERA,            /* 当前纪元序号 */
    ACH_M_MUTATIONS,      /* 已发现突变数 */
    ACH_M_RARE,           /* 已发现稀有突变数 */
    ACH_M_BUFFS,          /* 本纪收集增益次数 */
    ACH_M_INSIGHT,        /* 洞见等级 */
    ACH_M_LEGACY,         /* Legacy 四系等级合计 */
    ACH_M_NORMAL_DONE,    /* 已解锁的普通成就数（白金条目专用，递归排除自身） */
    ACH_M_COUNT
} AchievementMetric;

/* 内容参数：达成一条成就需要多少。这些是设计口径，不是 B 的规则数值，
 * 所以放在这里而不是 balance.h；改动它们不影响任何产出/成本计算。 */
#define ACH_T_SPECIES    4   /* 图鉴收集者 */
#define ACH_T_ERA        2   /* 纪元二重 */
#define ACH_T_MUTATIONS  5   /* 突变初现 */
#define ACH_T_BUFFS      10  /* 细胞猎手 */
#define ACH_T_INSIGHT    5   /* 洞见之光 */
#define ACH_T_LEGACY     8   /* 世代传承：四系合计 */

/* target 填这个值表示"目标由运行期决定"，由 ua_achievement_target() 覆盖：
 *   ACH_M_STAGE       → 本纪元的阶段上限（ua_era_stage_cap，8/10/13 只存在于 balance.h）
 *   ACH_M_NORMAL_DONE → 全表条目数 - 1（即除白金之外的全部） */
#define ACH_T_DYNAMIC (-1)

typedef struct {
    const char *name;
    const char *desc;
    AchievementMetric metric;
    int target;
} AchievementDef;

/* 顺序即显示顺序；白金固定排在最后，因为它的判定依赖其余条目。 */
static const AchievementDef kAchievementTable[] = {
    { "第一次分化", "完成一次物种分化",     ACH_M_DIVERGED,     1 },
    { "渡过危机",   "在一次环境危机中存活", ACH_M_CRISES,       1 },
    { "图鉴收集者", "累计发现 4 个物种",    ACH_M_SPECIES,      ACH_T_SPECIES },
    { "三线并行",   "同时维持 3 个活跃物种", ACH_M_SLOTS,       MAX_ACTIVE_SPECIES },
    { "抵达封顶",   "主谱系触到本纪上限",   ACH_M_STAGE,        ACH_T_DYNAMIC },
    { "纪元二重",   "进入第二个纪元",       ACH_M_ERA,          ACH_T_ERA },
    { "突变初现",   "累计收录 5 种突变",    ACH_M_MUTATIONS,    ACH_T_MUTATIONS },
    { "稀有之物",   "收录 1 种稀有突变",    ACH_M_RARE,         1 },
    { "细胞猎手",   "本纪收集 10 次增益",   ACH_M_BUFFS,        ACH_T_BUFFS },
    { "洞见之光",   "洞见升到 5 级",        ACH_M_INSIGHT,      ACH_T_INSIGHT },
    { "世代传承",   "Legacy 等级合计 8 级", ACH_M_LEGACY,       ACH_T_LEGACY },
    { "白金大神",   "解锁其余全部成就",     ACH_M_NORMAL_DONE,  ACH_T_DYNAMIC },
};

#define ACHIEVEMENT_COUNT ((int)(sizeof(kAchievementTable) / sizeof(kAchievementTable[0])))

/* 白金条目固定在最后一条；判定它时要排除自身，所以这里显式给个下标。 */
#define ACHIEVEMENT_PLATINUM_INDEX (ACHIEVEMENT_COUNT - 1)

#endif /* ACHIEVEMENTS_H */
