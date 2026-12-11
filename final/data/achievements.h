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
 *   实时派生；独立 Career 记录最佳进度与永久解锁，跨槽共享，不占规则存档字段。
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
    ACH_M_TERMINAL,       /* target 保存末端物种 ID */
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
    { "阳光铺到哪里，饭桌摆到哪里", "抵达光合菌席", ACH_M_TERMINAL, 20 },
    { "肥水不流外人田", "抵达固氮共生群", ACH_M_TERMINAL, 27 },
    { "玻璃房，也可以是堡垒", "抵达放射虫壳体", ACH_M_TERMINAL, 29 },
    { "嘴可以没有，饭不能断", "抵达热泉管虫", ACH_M_TERMINAL, 31 },
    { "海平面以下，也有天际线", "抵达珊瑚尖塔", ACH_M_TERMINAL, 32 },
    { "地下交通比地上还忙", "抵达昆虫都市", ACH_M_TERMINAL, 34 },
    { "这首歌，比歌手活得更久", "抵达鲸类文化", ACH_M_TERMINAL, 35 },
    { "路过的，都留下点资料", "抵达真菌档案馆", ACH_M_TERMINAL, 36 },
    { "陆地不够，向海要地址", "抵达海洋生态城", ACH_M_TERMINAL, 38 },
    { "恒星，请按零件分类", "抵达铁星熔炉", ACH_M_TERMINAL, 41 },
    { "原来我们一直在同一张网上", "抵达宇宙织网", ACH_M_TERMINAL, 45 },
    { "第一套房，毛坯交付", "抵达黏土支架细胞", ACH_M_TERMINAL, 51 },
    { "趁热，活一下", "抵达热微液滴", ACH_M_TERMINAL, 52 },
    { "气泡多了，也算一个社区", "抵达囊泡群落", ACH_M_TERMINAL, 53 },
    { "故事很薄，后续很长", "抵达核碱基薄膜", ACH_M_TERMINAL, 54 },
    { "再来一个我", "抵达早期复制体", ACH_M_TERMINAL, 55 },
    { "光少一点，也够开饭", "抵达绿硫细菌", ACH_M_TERMINAL, 57 },
    { "氢装上阵", "抵达氢营养菌", ACH_M_TERMINAL, 62 },
    { "借了阳光，没送氧气", "抵达不产氧光合菌", ACH_M_TERMINAL, 63 },
    { "有些工作，土壤会记得", "抵达硝化细菌", ACH_M_TERMINAL, 64 },
    { "深处的晚餐，自带气味", "抵达硫酸盐还原菌", ACH_M_TERMINAL, 65 },
    { "形象管理？没有这项", "抵达变形虫", ACH_M_TERMINAL, 69 },
    { "房间越住越多", "抵达有孔虫", ACH_M_TERMINAL, 71 },
    { "小小一只，自带几何美学", "抵达放射虫", ACH_M_TERMINAL, 72 },
    { "绿色生活，从水里开始", "抵达绿藻", ACH_M_TERMINAL, 73 },
    { "深一点，也有自己的光景", "抵达红藻", ACH_M_TERMINAL, 74 },
    { "这辆球形巴士，人人划桨", "抵达团藻球", ACH_M_TERMINAL, 78 },
    { "集合，我们换个活法", "抵达黏菌聚集体", ACH_M_TERMINAL, 79 },
    { "黏在一起，还能往上盖", "抵达菌膜高塔", ACH_M_TERMINAL, 80 },
    { "一层又一层，盖给时间看", "抵达叠层石建造者", ACH_M_TERMINAL, 81 },
    { "别掉队，饭在前面", "抵达群体鞭毛虫", ACH_M_TERMINAL, 82 },
    { "身材很薄，生活很完整", "抵达扁盘动物", ACH_M_TERMINAL, 83 },
    { "没有头，也有前进方向", "抵达丝盘虫", ACH_M_TERMINAL, 84 },
    { "从此，全身都是自己人", "抵达早期后生动物", ACH_M_TERMINAL, 85 },
    { "身段放低，路就宽了", "抵达扁形虫", ACH_M_TERMINAL, 86 },
    { "没有脑袋，照样乘风破浪", "抵达水母", ACH_M_TERMINAL, 87 },
    { "房子慢慢盖，子孙接着住", "抵达珊瑚虫", ACH_M_TERMINAL, 88 },
    { "看着像花，伸手试试？", "抵达海葵", ACH_M_TERMINAL, 89 },
    { "彩虹只是路过我的梳子", "抵达栉水母", ACH_M_TERMINAL, 90 },
    { "关上壳，慢慢挑晚餐", "抵达腕足滤食者", ACH_M_TERMINAL, 93 },
    { "身段柔软，主意不少", "抵达早期软体动物", ACH_M_TERMINAL, 95 },
    { "今天谁来当海底霸主？", "抵达海蝎", ACH_M_TERMINAL, 97 },
    { "把日子过成一个螺旋", "抵达菊石", ACH_M_TERMINAL, 99 },
    { "扎根海底，伸手等饭", "抵达海百合", ACH_M_TERMINAL, 100 },
    { "祖传房产，还在扩建", "抵达群体珊瑚", ACH_M_TERMINAL, 101 },
    { "壳里有田，开门晒饭", "抵达巨砗磲", ACH_M_TERMINAL, 102 },
    { "房子随身带，还能调浮力", "抵达鹦鹉螺", ACH_M_TERMINAL, 103 },
    { "这套设计，暂时不改", "抵达鲎", ACH_M_TERMINAL, 104 },
    { "没下巴，也咬得很认真", "抵达七鳃鳗", ACH_M_TERMINAL, 105 },
    { "这双鳍，看起来有点想法", "抵达肉鳍鱼", ACH_M_TERMINAL, 106 },
    { "两边都住，防晒另算", "抵达两栖动物", ACH_M_TERMINAL, 107 },
    { "请为低空飞行让路", "抵达巨型蜻蜓", ACH_M_TERMINAL, 110 },
    { "老派，但一直在线", "抵达苏铁", ACH_M_TERMINAL, 113 },
    { "蕨类也有长高的梦想", "抵达树蕨", ACH_M_TERMINAL, 114 },
    { "大地正在播放脚步声", "抵达恐龙群", ACH_M_TERMINAL, 116 },
    { "谁说爬行只能贴着地面？", "抵达翼龙", ACH_M_TERMINAL, 117 },
    { "回到海里，换个流线造型", "抵达鱼龙", ACH_M_TERMINAL, 118 },
    { "够不着的午饭，现在够得着了", "抵达蛇颈龙", ACH_M_TERMINAL, 119 },
    { "羽毛齐了，起飞另议", "抵达有羽猛禽", ACH_M_TERMINAL, 120 },
    { "大家都很大，我先藏好", "抵达早期哺乳动物", ACH_M_TERMINAL, 121 },
    { "出门带娃，自备口袋", "抵达有袋类", ACH_M_TERMINAL, 122 },
    { "下蛋和喂奶，我全都要", "抵达单孔类", ACH_M_TERMINAL, 123 },
    { "花开了，传粉的请进", "抵达开花植物", ACH_M_TERMINAL, 124 },
    { "没有树，也能撑起一个世界", "抵达草原", ACH_M_TERMINAL, 125 },
    { "关系网比树枝还复杂", "抵达灵长类群", ACH_M_TERMINAL, 126 },
    { "站起来，空出两只手", "抵达早期人族", ACH_M_TERMINAL, 127 },
    { "搬不动？那就多叫些人", "抵达巨石文化", ACH_M_TERMINAL, 128 },
    { "水往低处流，城沿两岸长", "抵达河流文明", ACH_M_TERMINAL, 129 },
    { "新配方，老野心", "抵达青铜帝国", ACH_M_TERMINAL, 130 },
    { "城市终于有了记性", "抵达文字之城", ACH_M_TERMINAL, 131 },
    { "风往哪里吹，生意做到哪里", "抵达海上贸易联盟", ACH_M_TERMINAL, 132 },
    { "家在路上，路在马下", "抵达骑马游牧者", ACH_M_TERMINAL, 133 },
    { "想来做客？先爬这座山", "抵达山地王国", ACH_M_TERMINAL, 134 },
    { "隔着一片海，也要聊一聊", "抵达岛屿酋邦", ACH_M_TERMINAL, 135 },
    { "烟囱接班，肌肉歇一会儿", "抵达工业国家", ACH_M_TERMINAL, 136 },
    { "远方开始按时到站", "抵达铁路网络", ACH_M_TERMINAL, 137 },
    { "城市烧开了", "抵达蒸汽都市", ACH_M_TERMINAL, 138 },
    { "命令比马跑得快多了", "抵达电报帝国", ACH_M_TERMINAL, 139 },
    { "地图上的空白，并不空", "抵达殖民舰队", ACH_M_TERMINAL, 140 },
    { "把远古的阳光踩进油门", "抵达石油经济", ACH_M_TERMINAL, 141 },
    { "一座城，亮给另一座城看", "抵达电网", ACH_M_TERMINAL, 142 },
    { "云层下面，慢慢靠站", "抵达飞艇时代", ACH_M_TERMINAL, 143 },
    { "大家听见了同一个声音", "抵达无线电文化", ACH_M_TERMINAL, 144 },
    { "千万人，赶上同一班早车", "抵达大众社会", ACH_M_TERMINAL, 145 },
    { "每天看十几次日出", "抵达轨道空间站", ACH_M_TERMINAL, 146 },
    { "今晚的地球，月亮很圆", "抵达月球殖民地", ACH_M_TERMINAL, 147 },
    { "红色星球，新增收货地址", "抵达火星定居点", ACH_M_TERMINAL, 148 },
    { "别许愿了，那是矿", "抵达小行星采矿者", ACH_M_TERMINAL, 149 },
    { "电费终于有了新算法", "抵达聚变经济", ACH_M_TERMINAL, 150 },
    { "去太空？按最上面那层", "抵达太空电梯", ACH_M_TERMINAL, 151 },
    { "顺光，不一定顺风", "抵达太阳帆舰队", ACH_M_TERMINAL, 152 },
    { "到站的人，还没有出生", "抵达世代飞船", ACH_M_TERMINAL, 153 },
    { "装修期间，请戴好头盔", "抵达行星改造工程", ACH_M_TERMINAL, 154 },
    { "时差问题，升级了", "抵达行星际联盟", ACH_M_TERMINAL, 155 },
    { "请各位处理器依次发言", "抵达机器议会", ACH_M_TERMINAL, 158 },
    { "给太阳量了一圈腰围", "抵达戴森环", ACH_M_TERMINAL, 159 },
    { "挖矿挖到了太阳身上", "抵达恒星采掘者", ACH_M_TERMINAL, 160 },
    { "想法很多，外面还套着一层", "抵达套娃脑", ACH_M_TERMINAL, 161 },
    { "这次搬家，带上太阳", "抵达恒星引擎", ACH_M_TERMINAL, 163 },
    { "播下引力，收获能量", "抵达黑洞农场", ACH_M_TERMINAL, 164 },
    { "连接方式有点难以想象", "抵达量子网络", ACH_M_TERMINAL, 165 },
    { "睡着以后，世界继续施工", "抵达梦境引擎", ACH_M_TERMINAL, 167 },
    { "每一朵浪，都认得某个人", "抵达记忆海洋", ACH_M_TERMINAL, 168 },
    { "两个想法之间，修了一条路", "抵达概念网格", ACH_M_TERMINAL, 169 },
    { "有些念头，种下去会开花", "抵达思想花园", ACH_M_TERMINAL, 170 },
    { "这里的建筑，都想过自己", "抵达心智之城", ACH_M_TERMINAL, 171 },
    { "无数小念头，堆出大景观", "抵达思维之礁", ACH_M_TERMINAL, 172 },
    { "每条分岔，都有它的理由", "抵达逻辑森林", ACH_M_TERMINAL, 173 },
    { "换个想法，整个世界都动了", "抵达范式蜂群", ACH_M_TERMINAL, 174 },
    { "有些浪，拍在理解的岸上", "抵达认知潮汐", ACH_M_TERMINAL, 175 },
    { "今天织什么样的星空？", "抵达宇宙织机", ACH_M_TERMINAL, 176 },
    { "连散场，都能种出点东西", "抵达熵之花园", ACH_M_TERMINAL, 177 },
    { "下一站，另一种可能", "抵达多元宇宙桥", ACH_M_TERMINAL, 178 },
    { "结局也需要分类存放", "抵达欧米伽档案馆", ACH_M_TERMINAL, 179 },
    { "往前追，终于追到了问号", "抵达第一因", ACH_M_TERMINAL, 180 },
    { "灯还亮着，有人在看", "抵达最终观测者", ACH_M_TERMINAL, 181 },
    { "昨天和明天，打了个结", "抵达时间织网", ACH_M_TERMINAL, 182 },
    { "规则不合用？重新铸一套", "抵达法则熔炉", ACH_M_TERMINAL, 183 },
    { "什么都没有，也能开花", "抵达虚空之花", ACH_M_TERMINAL, 184 },
    { "宇宙终于想通了自己", "抵达绝对心智", ACH_M_TERMINAL, 185 },
    { "阳光记账，碳来入账", "抵达固碳微菌", ACH_M_TERMINAL, 186 },
    { "没有氧气，就用硫凑合", "抵达硫呼吸菌", ACH_M_TERMINAL, 187 },
    { "别人剩下的，也是饭", "抵达腐生小球菌", ACH_M_TERMINAL, 188 },
    { "铁锈味，是开饭的信号", "抵达铁氧化菌毯", ACH_M_TERMINAL, 189 },
    { "腌得住别人，腌不住我", "抵达盐晶古菌", ACH_M_TERMINAL, 190 },
    { "一个人转不动，一群人能", "抵达群游螺旋菌", ACH_M_TERMINAL, 191 },
    { "红光不够，紫光来补", "抵达嗜光紫菌", ACH_M_TERMINAL, 192 },
    { "哪里有味，哪里就有我", "抵达腐食线菌", ACH_M_TERMINAL, 193 },
    { "你出糖，我出硫", "抵达共生菌团", ACH_M_TERMINAL, 194 },
    { "水越烫，长得越稳", "抵达热泉光合席", ACH_M_TERMINAL, 195 },
    { "先造壳，再谈理想", "抵达硅鞭藻", ACH_M_TERMINAL, 196 },
    { "有了核，账算得更细", "抵达硫氧化真核", ACH_M_TERMINAL, 197 },
    { "看见即吞下", "抵达吞噬变形虫", ACH_M_TERMINAL, 198 },
    { "一块一块，铺出海底", "抵达钙质藻席", ACH_M_TERMINAL, 199 },
    { "黑暗里也有热饭", "抵达深海热泉古核", ACH_M_TERMINAL, 200 },
    { "追得上，就吃得着", "抵达双鞭毛捕食者", ACH_M_TERMINAL, 201 },
    { "围成一圈，效率翻倍", "抵达群体领鞭虫", ACH_M_TERMINAL, 202 },
    { "酸不死，就长得红", "抵达嗜酸红藻", ACH_M_TERMINAL, 203 },
    { "住进来，就别走了", "抵达内共生藻类", ACH_M_TERMINAL, 204 },
    { "吃掉你，也继承你的房客", "抵达次级共生捕食者", ACH_M_TERMINAL, 205 },
    { "水穿过我，饭留下来", "抵达滤食海绵", ACH_M_TERMINAL, 206 },
    { "慢，但能留下石头", "抵达叠层石光合席", ACH_M_TERMINAL, 207 },
    { "我搬家，你做饭", "抵达硫氧化蠕虫", ACH_M_TERMINAL, 208 },
    { "没有光，还有硫", "抵达硫氧化水螅", ACH_M_TERMINAL, 209 },
    { "一节一节往前拱", "抵达分节钻泥虫", ACH_M_TERMINAL, 210 },
    { "大家盖房，大家住", "抵达苔藓虫群体", ACH_M_TERMINAL, 211 },
    { "管子外面，随它滚", "抵达嗜热管虫", ACH_M_TERMINAL, 212 },
    { "薄一点，亮一点", "抵达光合扁虫", ACH_M_TERMINAL, 213 },
    { "先学会定居，再谈建礁", "抵达珊瑚虫前体", ACH_M_TERMINAL, 214 },
    { "饿了就晒一会儿", "抵达共生扁虫", ACH_M_TERMINAL, 215 },
    { "肚子里终于有地方了", "抵达真体腔蠕虫", ACH_M_TERMINAL, 216 },
    { "同一个身体，不同的岗位", "抵达群体水螅", ACH_M_TERMINAL, 217 },
    { "晒着太阳，也伸着触手", "抵达光合海葵", ACH_M_TERMINAL, 218 },
    { "先漂一阵，再定居", "抵达甲壳幼虫", ACH_M_TERMINAL, 219 },
    { "能游能爬，两套本事", "抵达软体幼体", ACH_M_TERMINAL, 220 },
    { "水温八十度，正好", "抵达极端热泉虾", ACH_M_TERMINAL, 221 },
    { "鳃里住着一支化工厂", "抵达化能共生贝", ACH_M_TERMINAL, 222 },
    { "房租用糖付", "抵达藻类共生珊瑚", ACH_M_TERMINAL, 223 },
    { "石头也能当土壤", "抵达菌藻地衣", ACH_M_TERMINAL, 224 },
    { "走到哪，饭桌搬到哪", "抵达深海化能蟹", ACH_M_TERMINAL, 225 },
    { "壳是盔甲，也是骨架", "抵达甲壳类", ACH_M_TERMINAL, 226 },
    { "有了脊梁，才敢远游", "抵达早期鱼类", ACH_M_TERMINAL, 227 },
    { "一层藻，一层礁", "抵达藻礁建造者", ACH_M_TERMINAL, 228 },
    { "壳里藏着一整套滤网", "抵达双壳腕足类", ACH_M_TERMINAL, 229 },
    { "热泉边上，排成一排", "抵达化能贻贝", ACH_M_TERMINAL, 230 },
    { "我们是一张活的网", "抵达群体苔虫", ACH_M_TERMINAL, 231 },
    { "越深越热，越自在", "抵达深海热泉蟹", ACH_M_TERMINAL, 232 },
    { "礁石的胶水", "抵达珊瑚藻", ACH_M_TERMINAL, 233 },
    { "两条腿走路，稳", "抵达光合共生海绵", ACH_M_TERMINAL, 234 },
    { "一簇一簇，贴着热泉", "抵达化能管虫", ACH_M_TERMINAL, 235 },
    { "上岸第一步，摔了也值", "抵达早期四足类", ACH_M_TERMINAL, 236 },
    { "长高一点，光多一点", "抵达石松林", ACH_M_TERMINAL, 237 },
    { "小时候和长大后，不是同一种生活", "抵达昆虫群落", ACH_M_TERMINAL, 238 },
    { "氧气多，个头就大", "抵达巨型节肢", ACH_M_TERMINAL, 239 },
    { "蛋里有自己的小池塘", "抵达早期羊膜类", ACH_M_TERMINAL, 240 },
    { "贴着地，才活得久", "抵达火山苔原", ACH_M_TERMINAL, 241 },
    { "没有光，还有味道", "抵达硫化洞穴鱼", ACH_M_TERMINAL, 242 },
    { "一平方米，能存一桶水", "抵达苔藓湿原", ACH_M_TERMINAL, 243 },
    { "水和叶，一起铺开", "抵达沼泽蕨类", ACH_M_TERMINAL, 244 },
    { "慢一点，也能活", "抵达洞穴化能螈", ACH_M_TERMINAL, 245 },
    { "体温自己管，孩子自己带", "抵达早期哺乳形类", ACH_M_TERMINAL, 246 },
    { "叶子细一点，冬天好过", "抵达针叶林", ACH_M_TERMINAL, 247 },
    { "一个巢，一套规矩", "抵达社会昆虫", ACH_M_TERMINAL, 248 },
    { "跑得快，才追得上", "抵达兽脚类", ACH_M_TERMINAL, 249 },
    { "上岸以后，又下水了", "抵达海洋爬行类", ACH_M_TERMINAL, 250 },
    { "三个月，够活一年", "抵达极地苔原", ACH_M_TERMINAL, 251 },
    { "深海无光，仍有饭", "抵达化能深海鱼", ACH_M_TERMINAL, 252 },
    { "开一次花，招一批客", "抵达开花灌丛", ACH_M_TERMINAL, 253 },
    { "被吃掉，也是一种传播", "抵达被子植物", ACH_M_TERMINAL, 254 },
    { "壳硬，胃更硬", "抵达深海化能蟹类", ACH_M_TERMINAL, 255 },
    { "星光的边角料，也够吃", "抵达星光藻场", ACH_M_TERMINAL, 256 },
    { "你的前提，归我了", "抵达概念捕食者", ACH_M_TERMINAL, 257 },
    { "每个人都记得整座城", "抵达记忆群城", ACH_M_TERMINAL, 258 },
    { "什么都没有，也能长出花", "抵达真空花园", ACH_M_TERMINAL, 259 },
    { "越乱，越有得收", "抵达熵光织网", ACH_M_TERMINAL, 260 },
    { "最后一个，也捡", "抵达终末拾荒者", ACH_M_TERMINAL, 261 },
    { "每一种可能，都有一票", "抵达万有议会", ACH_M_TERMINAL, 262 },
    { "缩到最小，才走得最远", "抵达虚空孢子", ACH_M_TERMINAL, 263 },
    { "白金大神",   "解锁其余全部成就",     ACH_M_NORMAL_DONE,  ACH_T_DYNAMIC },
};

#define ACHIEVEMENT_COUNT ((int)(sizeof(kAchievementTable) / sizeof(kAchievementTable[0])))

/* 白金条目固定在最后一条；判定它时要排除自身，所以这里显式给个下标。 */
#define ACHIEVEMENT_PLATINUM_INDEX (ACHIEVEMENT_COUNT - 1)

#endif /* ACHIEVEMENTS_H */
