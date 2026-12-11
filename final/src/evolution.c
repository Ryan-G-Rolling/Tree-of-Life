/*
 * Member B · evolution.c
 * 突变池、候选生成、突变应用、物种分化与物种产率
 *
 * 数据来源：02-数据与计算规则 §5、§6、§8
 * 本文件不包含 raylib.h；不直接推进模拟，只计算并返回结果。
 */

#include "evolution.h"
#include "buffs.h"
#include "environment.h"
#include "legacy.h"
#include "balance.h"

#include <math.h>
#include <limits.h>
#include <string.h>

/* 字段顺序：name, description, dna, atp%, biomass%, dna%, cap%, growth%,
 *           traits[HEAT, COLD, LOW_LIGHT, OXYGEN, TOXIN], rarity,
 *           min_phase, max_phase, requires_mutation, requires_branch, requires_level */
static const MutationDef k_mutations[MUTATION_COUNT] = {
    /* 0 Cell Membrane */
    { "细胞膜", "更坚韧的膜锁住生物量、挡住毒素。",
      12.0, 0.0, 0.10, 0.0, 0.0, 0.0, { 0, 0, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 1 Photosynthesis（第十轮：取消阶段上限，阶段 2 之后补课价格 ×2） */
    { "光合作用", "把光转化为 ATP，高温弱、弱光强。",
      18.0, 0.25, 0.0, 0.0, 0.0, 0.0, { 0, 0, -1, 0, 0 },
      0, 0, -1, -1, -1, -1 },
    /* 2 Chemosynthesis（第十轮：同上） */
    { "化学合成", "从化学梯度中提取生物量。",
      18.0, 0.0, 0.20, 0.0, 0.0, 0.0, { 0, 0, 2, 0, 0 },
      0, 0, -1, -1, -1, -1 },
    /* 3 Cell Wall */
    { "细胞壁", "坚硬的壁抬高种群上限。",
      22.0, 0.0, 0.0, 0.0, 0.20, 0.0, { 0, 1, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 4 Heat Resistance */
    { "耐热性", "热激蛋白让高温下仍稳定生长。",
      28.0, 0.0, 0.0, 0.0, 0.0, 0.05, { 2, 0, 0, 0, 0 },
      0, 0, -1, -1, -1, -1 },
    /* 5 Cold Resistance */
    { "耐寒性", "抗冻化合物保护寒冷中的细胞。",
      28.0, 0.0, 0.05, 0.0, 0.0, 0.0, { 0, 2, 0, 0, 0 },
      0, 0, -1, -1, -1, -1 },
    /* 6 Nucleus */
    { "细胞核", "区室化的 DNA 提升复制效率。",
      45.0, 0.0, 0.0, 0.30, 0.0, 0.0, { 0, 0, 0, 1, 0 },
      0, 1, -1, -1, -1, -1 },
    /* 7 Mitochondria */
    { "线粒体", "有氧呼吸成倍提高 ATP 产出。",
      55.0, 0.30, 0.0, 0.0, 0.0, 0.0, { 0, 0, 0, 2, 0 },
      0, 1, -1, MUTATION_NUCLEUS, -1, -1 },
    /* 8 Multicellularity */
    { "多细胞化", "细胞分化支撑更大的体型。",
      90.0, 0.0, 0.20, 0.0, 0.40, 0.0, { 0, 1, 0, 0, 0 },
      0, 2, -1, -1, -1, -1 },
    /* 9 Toxin Resistance */
    { "耐毒性", "在毒素损伤基因组前将其排出。",
      50.0, 0.0, 0.0, 0.05, 0.0, 0.0, { 0, 0, 0, 0, 2 },
      1, 0, -1, -1, -1, -1 },
    /* 10 Efficient Respiration（第三轮：取消永久等级前置，单纪元内也可发现） */
    { "高效呼吸", "更先进的代谢榨出更多 ATP。",
      80.0, 0.35, 0.0, 0.0, 0.0, 0.0, { 0, 0, 0, 1, 0 },
      1, 0, -1, -1, -1, -1 },
    /* 11 Adaptive Hypermutation（第三轮：同上，避免内容发现被永久等级卡死） */
    { "适应性超突变", "抗压复制重塑基因组。",
      100.0, 0.0, 0.0, 0.25, 0.0, 0.0, { 1, 1, 0, 0, 0 },
      2, 0, -1, -1, -1, -1 },
    /* 12 Cell Differentiation */
    { "细胞分化", "组织承担专门角色，抬高上限。",
      110.0, 0.0, 0.15, 0.0, 0.30, 0.06, { 0, 0, 0, 0, 0 },
      0, 3, -1, MUTATION_MULTICELLULARITY, -1, -1 },
    /* 13 Neural Signaling */
    { "神经信号", "信号网络协调整个群落。",
      130.0, 0.20, 0.0, 0.15, 0.0, 0.04, { 0, 0, 0, 1, 0 },
      1, 4, -1, MUTATION_NUCLEUS, -1, -1 },
    /* 14 Symbiotic Nitrogen Fixation */
    { "共生固氮", "伙伴微生物开启新的养分循环。",
      95.0, 0.0, 0.25, 0.0, 0.0, 0.0, { 0, 0, 1, 0, 0 },
      0, 3, -1, MUTATION_CHEMOSYNTHESIS, -1, -1 },
    /* 15 Extremozyme Cocktail */
    { "极端酶鸡尾酒", "跨温度极值都能工作的酶组合。",
      90.0, 0.0, 0.0, 0.0, 0.0, 0.05, { 2, 2, 0, 0, 0 },
      0, 3, -1, MUTATION_HEAT_RESISTANCE, -1, -1 },
    /* 16 Quorum Sensing */
    { "密度感应", "种群越过阈值后细胞协同行动。",
      105.0, 0.0, 0.0, 0.0, 0.25, 0.08, { 0, 0, 0, 1, 0 },
      0, 3, -1, MUTATION_MULTICELLULARITY, -1, -1 },
    /* 17 Ecosystem Engineering */
    { "生态系统工程", "群落把环境改造成对自己有利。",
      150.0, 0.0, 0.30, 0.0, 0.0, 0.0, { 0, 0, 0, 0, 2 },
      1, 4, -1, MUTATION_TOXIN_RESISTANCE, -1, -1 },
    /* 18 Decomposer Enzymes（第四轮：真菌网络前置） */
    { "分解酶", "把碎屑分解为可用生物量。",
      85.0, 0.0, 0.25, 0.10, 0.0, 0.0, { 0, 0, 0, 0, 1 },
      0, 2, -1, MUTATION_MULTICELLULARITY, -1, -1 },
    /* 19 Photosymbiosis（第四轮：珊瑚共生体前置） */
    { "光合共生", "藻类伙伴以糖换取庇护。",
      95.0, 0.20, 0.15, 0.0, 0.10, 0.0, { 0, 0, 1, 0, 0 },
      1, 2, -1, MUTATION_PHOTOSYNTHESIS, -1, -1 },
    /* 20 Chitin Wall */
    { "几丁质壁", "柔性甲壳抬高种群上限。",
      70.0, 0.0, 0.15, 0.0, 0.30, 0.0, { 0, 1, 0, 0, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 21 Nitrogen Sense */
    { "氮感知", "感知固氮并加快复制。",
      75.0, 0.0, 0.0, 0.25, 0.0, 0.04, { 0, 0, 0, 0, 1 },
      0, 2, -1, MUTATION_CHEMOSYNTHESIS, -1, -1 },
    /* 22 Mycorrhizal Symbiosis（第六轮：菌根网络前置） */
    { "菌根共生", "根与真菌跨越群落交换养分。",
      120.0, 0.0, 0.30, 0.15, 0.10, 0.05, { 0, 1, 0, 0, 1 },
      1, 4, -1, MUTATION_SYMBIOTIC_NITROGEN_FIXATION, -1, -1 },
    /* 23 Reef Architecture（第六轮：礁城前置） */
    { "礁石建筑", "分层矿物骨架承载密集的礁石之城。",
      110.0, 0.15, 0.20, 0.0, 0.25, 0.05, { 0, 0, 1, 0, 0 },
      0, 3, -1, MUTATION_PHOTOSYMBIOSIS, -1, -1 },
    /* 24 Abstract Thought（第七轮：智慧生命前置） */
    { "抽象思维", "能提前规划并传递思想的头脑。",
      180.0, 0.20, 0.0, 0.20, 0.20, 0.06, { 0, 0, 0, 2, 0 },
      2, 5, -1, MUTATION_NEURAL_SIGNALING, -1, -1 },
    /* 25 Planetary Industry（第七轮：技术圈前置） */
    { "行星工业", "工业重塑整个生物圈。",
      220.0, 0.25, 0.30, 0.0, 0.30, 0.06, { 0, 0, 0, 0, 2 },
      2, 6, -1, MUTATION_ABSTRACT_THOUGHT, -1, -1 },
    /* 26 Signal Literacy */
    { "信号识读", "信号被读取、储存与重组。",
      160.0, 0.0, 0.0, 0.30, 0.0, 0.05, { 0, 0, 0, 2, 0 },
      1, 5, -1, MUTATION_QUORUM_SENSING, -1, -1 },
    /* 27 Language（第八轮：文明前置） */
    { "语言", "共享符号让整颗行星共同规划。",
      260.0, 0.15, 0.0, 0.20, 0.20, 0.05, { 0, 0, 0, 2, 1 },
      2, 7, -1, MUTATION_ABSTRACT_THOUGHT, -1, -1 },
    /* 28 Rocketry（第八轮：太空时代前置） */
    { "火箭技术", "重型工业抵达轨道。",
      420.0, 0.25, 0.20, 0.0, 0.30, 0.05, { 2, 0, 0, 2, 0 },
      2, 8, -1, MUTATION_LANGUAGE, -1, -1 },
    /* 29 Recursive Self-Improvement（第八轮：奇点前置） */
    { "递归自我改进", "智能改进改进它自身的机器。",
      700.0, 0.35, 0.0, 0.35, 0.40, 0.08, { 2, 2, 2, 2, 2 },
      2, 9, -1, MUTATION_ROCKETRY, -1, -1 },
    /* 30 Urbanization */
    { "城市化", "密集城市提高生物量与种群上限。",
      200.0, 0.0, 0.25, 0.0, 0.40, 0.0, { 0, 0, 0, 0, 1 },
      1, 7, -1, MUTATION_LANGUAGE, -1, -1 },
    /* 31 Orbital Habitats */
    { "轨道居所", "轨道上的居所成倍提高承载上限。",
      320.0, 0.0, 0.25, 0.0, 0.50, 0.0, { 0, 0, 0, 1, 0 },
      1, 8, -1, MUTATION_ROCKETRY, -1, -1 },
    /* 32 Machine Intelligence */
    { "机器智能", "机器把心智延伸进每个过程。",
      500.0, 0.40, 0.0, 0.30, 0.25, 0.06, { 0, 0, 0, 2, 0 },
      2, 8, -1, MUTATION_ABSTRACT_THOUGHT, -1, -1 },
    /* 33 Omega Point（第十二轮：阶段 11 前置） */
    { "欧米伽点", "过程把现实的每一层折叠为一次意志。",
      200.0, 0.50, 0.0, 0.40, 0.50, 0.08, { 1, 1, 1, 1, 1 },
      2, 10, -1, MUTATION_RECURSIVE_SELF_IMPROVEMENT, -1, -1 },
    /* 34–43：第十三轮，侧支前置与构筑件 */
    { "Photonic Skin", "A light-absorbing skin feeds the mat directly.",
      60.0, 0.30, 0.0, 0.0, 0.10, 0.0, { 0, 0, -1, 0, 0 },
      1, 2, -1, MUTATION_PHOTOSYMBIOSIS, -1, -1 },
    { "Sulfur Metabolism", "Sulfur bonds replace oxygen as the energy carrier.",
      55.0, 0.0, 0.30, 0.0, 0.0, 0.02, { 1, 0, 1, 0, 2 },
      1, 1, -1, MUTATION_CHEMOSYNTHESIS, -1, -1 },
    { "Chitin Scaffold", "A scaffolding of chitin raises the colony ceiling.",
      80.0, 0.0, 0.10, 0.0, 0.30, 0.05, { 0, 1, 0, 0, 0 },
      0, 3, -1, MUTATION_CHITIN_WALL, -1, -1 },
    { "Enzyme Cascade", "Chained enzymes squeeze more from every scrap.",
      90.0, 0.0, 0.25, 0.15, 0.0, 0.0, { 0, 0, 0, 0, 1 },
      1, 4, -1, MUTATION_DECOMPOSER_ENZYMES, -1, -1 },
    { "Collective Memory", "The hive stores and recalls everything it learns.",
      140.0, 0.0, 0.0, 0.20, 0.15, 0.0, { 0, 0, 0, 0, 0 },
      2, 6, -1, MUTATION_QUORUM_SENSING, -1, -1 },
    { "Orbital Industry", "Orbit-side factories build for the whole swarm.",
      200.0, 0.30, 0.0, 0.20, 0.0, 0.0, { 0, 0, 0, 2, 0 },
      2, 9, -1, MUTATION_ORBITAL_HABITATS, -1, -1 },
    { "Symbiotic Cognition", "Partner minds think together, faster than alone.",
      120.0, 0.15, 0.0, 0.0, 0.10, 0.02, { 0, 0, 0, 0, 0 },
      1, 5, -1, MUTATION_NEURAL_SIGNALING, -1, -1 },
    { "Cryo Archive", "A frozen archive protects the genome from any shock.",
      110.0, 0.0, 0.0, 0.30, 0.0, 0.0, { 0, 2, 0, 0, 0 },
      1, 7, -1, -1, -1, -1 },
    { "Atmospheric Control", "The biosphere steers its own climate.",
      130.0, 0.0, 0.10, 0.0, 0.10, 0.08, { 1, 1, 0, 0, 0 },
      1, 8, -1, -1, -1, -1 },
    { "Deep Time Archive", "Ten billion years of data, compressed.",
      150.0, 0.0, 0.0, 0.25, 0.0, 0.0, { 0, 0, 0, 0, 0 },
      2, 10, -1, MUTATION_RECURSIVE_SELF_IMPROVEMENT, -1, -1 },
    /* 44–63：第十四轮，新侧支前置与阶段 12/13 构筑 */
    { "Thermophilic Enzymes", "Heat-stable enzymes keep output steady on hot rock.",
      45.0, 0.0, 0.10, 0.0, 0.0, 0.05, { 2, 0, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    { "Nitroplast", "An internal organelle fixes nitrogen for the whole colony.",
      95.0, 0.10, 0.20, 0.0, 0.0, 0.04, { 0, 0, 0, 1, 0 },
      1, 2, -1, MUTATION_NITROGEN_SENSE, -1, -1 },
    { "Amoeboid Movement", "The colony crawls towards food instead of waiting.",
      60.0, 0.05, 0.12, 0.10, 0.0, 0.04, { 0, 0, 0, 0, 0 },
      0, 2, -1, -1, -1, -1 },
    { "Silica Shell", "A glass shell raises the ceiling and absorbs shocks.",
      85.0, 0.0, 0.0, 0.0, 0.25, 0.0, { 1, 1, 0, 0, 1 },
      0, 2, -1, MUTATION_CHITIN_WALL, -1, -1 },
    { "Symbiotic Lichen", "Algae and fungi share one durable body.",
      110.0, 0.10, 0.15, 0.0, 0.15, 0.0, { 1, 0, 0, 0, 0 },
      1, 3, -1, MUTATION_PHOTOSYMBIOSIS, -1, -1 },
    { "Hemoglobin", "An oxygen carrier lets the colony grow at the vent.",
      130.0, 0.15, 0.10, 0.0, 0.0, 0.0, { 2, 0, 0, 2, 0 },
      1, 2, -1, MUTATION_SULFUR_METABOLISM, -1, -1 },
    { "Bioluminescence", "Light is made, not only captured.",
      100.0, 0.20, 0.0, 0.05, 0.0, 0.0, { 0, 0, -1, 0, 0 },
      0, 4, -1, MUTATION_PHOTONIC_SKIN, -1, -1 },
    { "Neural Lace", "A fine network threads every cell into one nervous system.",
      170.0, 0.10, 0.0, 0.15, 0.05, 0.0, { 0, 0, 0, 1, 0 },
      1, 5, -1, MUTATION_NEURAL_SIGNALING, -1, -1 },
    { "Echolocation", "Sound maps the world in the dark.",
      190.0, 0.15, 0.0, 0.10, 0.0, 0.04, { 0, 0, 0, 1, 0 },
      1, 6, -1, MUTATION_NEURAL_SIGNALING, -1, -1 },
    { "Chemical Language", "A vocabulary of molecules carries every idea.",
      240.0, 0.0, 0.0, 0.25, 0.10, 0.0, { 0, 0, 0, 1, 0 },
      2, 6, -1, MUTATION_LANGUAGE, -1, -1 },
    { "Distributed Memory", "The colony remembers in every cell at once.",
      160.0, 0.0, 0.0, 0.20, 0.15, 0.0, { 0, 0, 0, 0, 0 },
      1, 5, -1, MUTATION_SIGNAL_LITERACY, -1, -1 },
    { "Fusion Torch", "Bottled star-fire pushes ships past the home world.",
      380.0, 0.25, 0.20, 0.0, 0.20, 0.0, { 2, 0, 0, 1, 0 },
      2, 8, -1, MUTATION_ROCKETRY, -1, -1 },
    { "Seasteading", "Floating settlements farm the open ocean.",
      260.0, 0.10, 0.20, 0.0, 0.20, 0.0, { 0, 0, 0, 1, 0 },
      1, 7, -1, MUTATION_URBANIZATION, -1, -1 },
    { "Dyson Collectors", "A collector grid drinks the star's whole output.",
      450.0, 0.30, 0.0, 0.0, 0.25, 0.0, { 1, 1, 0, 0, 0 },
      2, 9, -1, MUTATION_ORBITAL_HABITATS, -1, -1 },
    { "Warp Probe", "Probes cross interstellar space and report back.",
      520.0, 0.20, 0.0, 0.25, 0.15, 0.0, { 1, 1, 1, 1, 1 },
      2, 9, -1, MUTATION_ROCKETRY, -1, -1 },
    { "Stellar Foundry", "A star is taken apart and rebuilt as a machine.",
      650.0, 0.30, 0.25, 0.0, 0.25, 0.0, { 2, 1, 0, 0, 0 },
      2, 10, -1, MUTATION_MACHINE_INTELLIGENCE, -1, -1 },
    { "Quantum Cognition", "Thought runs on entangled states.",
      800.0, 0.30, 0.0, 0.30, 0.20, 0.0, { 2, 2, 2, 2, 2 },
      2, 11, -1, MUTATION_RECURSIVE_SELF_IMPROVEMENT, -1, -1 },
    { "Multiverse Tuning", "Every branch of possibility is adjusted at once.",
      900.0, 0.30, 0.25, 0.20, 0.25, 0.0, { 2, 2, 2, 2, 2 },
      2, 11, -1, MUTATION_OMEGA_POINT, -1, -1 },
    { "Cosmic Awareness", "The process perceives the whole cosmos as itself.",
      750.0, 0.35, 0.0, 0.25, 0.25, 0.0, { 2, 2, 2, 2, 2 },
      2, 11, -1, MUTATION_OMEGA_POINT, -1, -1 },
    { "Entropy Reversal", "Decay is redirected into structure.",
      950.0, 0.40, 0.30, 0.30, 0.30, 0.0, { 3, 3, 3, 3, 3 },
      /* v9 P0-18：阶段 13 不再吃保底，改为提高抽取权重（稀有 20 → 普通 100），
       * 让“最深的最后一步”保持稀有但可遇到（目标 1–8%）。 */
      0, 12, -1, MUTATION_COSMIC_AWARENESS, -1, -1 },
    /* 第十五轮：阶段 0 · 第 1 支 */
    { "Lipid Repair", "A stage-0 adaptation that improves light capture.",
      13.5, 0.04, 0.06, 0.04, 0.05, 0.01, { 2, 0, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 2 支 */
    { "RNA Proofreading", "A stage-0 adaptation that improves chemical energy.",
      13.8, 0.05, 0.06, 0.05, 0.06, 0.01, { 0, 2, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 3 支 */
    { "Mineral Catalysis", "A stage-0 adaptation that improves detritus recycling.",
      14.1, 0.06, 0.07, 0.03, 0.07, 0.02, { 0, 0, 2, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 4 支 */
    { "Proton Gradient", "A stage-0 adaptation that improves armour.",
      14.4, 0.06, 0.05, 0.04, 0.05, 0.01, { 0, 0, 0, 2, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 5 支 */
    { "Vesicle Fission", "A stage-0 adaptation that improves speed.",
      14.7, 0.04, 0.06, 0.04, 0.06, 0.01, { 1, 1, 0, 0, 1 },
      0, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 6 支 */
    { "Surface Adhesion", "A stage-0 adaptation that improves symbiosis.",
      15.0, 0.05, 0.06, 0.05, 0.07, 0.02, { 1, 0, 1, 0, 0 },
      1, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 7 支 */
    { "渗透调节", "A stage-0 adaptation that improves colony coordination.",
      15.3, 0.06, 0.07, 0.03, 0.05, 0.01, { 0, 1, 0, 1, 0 },
      1, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 8 支 */
    { "UV Screening", "A stage-0 adaptation that improves storage.",
      15.6, 0.06, 0.05, 0.04, 0.06, 0.01, { 0, 0, 1, 1, 0 },
      1, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 9 支 */
    { "Thermal Buffering", "A stage-0 adaptation that improves defence.",
      15.9, 0.04, 0.06, 0.04, 0.07, 0.02, { 2, 0, 0, 0, 0 },
      2, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 0 · 第 10 支 */
    { "Prebiotic Cycling", "A stage-0 adaptation that improves reproduction.",
      16.2, 0.05, 0.06, 0.05, 0.05, 0.01, { 0, 0, 0, 0, 2 },
      2, 0, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 1 支 */
    { "Bacteriorhodopsin", "A stage-1 adaptation that improves light capture.",
      22.5, 0.06, 0.07, 0.05, 0.07, 0.01, { 2, 0, 0, 0, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 2 支 */
    { "Sulfur Oxidation", "A stage-1 adaptation that improves chemical energy.",
      23.0, 0.06, 0.07, 0.06, 0.07, 0.01, { 0, 2, 0, 0, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 3 支 */
    { "Methanogenesis", "A stage-1 adaptation that improves detritus recycling.",
      23.5, 0.07, 0.08, 0.04, 0.09, 0.02, { 0, 0, 2, 0, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 4 支 */
    { "Salt Pump", "A stage-1 adaptation that improves armour.",
      24.0, 0.08, 0.06, 0.05, 0.07, 0.01, { 0, 0, 0, 2, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 5 支 */
    { "Acid Shield", "A stage-1 adaptation that improves speed.",
      24.5, 0.06, 0.07, 0.05, 0.07, 0.01, { 1, 1, 0, 0, 1 },
      0, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 6 支 */
    { "Iron Chelation", "A stage-1 adaptation that improves symbiosis.",
      25.0, 0.06, 0.07, 0.06, 0.09, 0.02, { 1, 0, 1, 0, 0 },
      1, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 7 支 */
    { "Hydrogenase", "A stage-1 adaptation that improves colony coordination.",
      25.5, 0.07, 0.08, 0.04, 0.07, 0.01, { 0, 1, 0, 1, 0 },
      1, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 8 支 */
    { "Photosystem I", "A stage-1 adaptation that improves storage.",
      26.0, 0.08, 0.06, 0.05, 0.07, 0.01, { 0, 0, 1, 1, 0 },
      1, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 9 支 */
    { "Nitrite Oxidase", "A stage-1 adaptation that improves defence.",
      26.5, 0.06, 0.07, 0.05, 0.09, 0.02, { 2, 0, 0, 0, 0 },
      2, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 1 · 第 10 支 */
    { "Sulfate Reduction", "A stage-1 adaptation that improves reproduction.",
      27.0, 0.06, 0.07, 0.06, 0.07, 0.01, { 0, 0, 0, 0, 2 },
      2, 1, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 1 支 */
    { "Silica Frustule", "A stage-2 adaptation that improves light capture.",
      36.0, 0.07, 0.08, 0.06, 0.08, 0.01, { 2, 0, 0, 0, 1 },
      0, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 2 支 */
    { "Cellulose Plate", "A stage-2 adaptation that improves chemical energy.",
      36.8, 0.08, 0.09, 0.07, 0.09, 0.02, { 0, 2, 0, 0, 1 },
      0, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 3 支 */
    { "Ciliary Beat", "A stage-2 adaptation that improves detritus recycling.",
      37.6, 0.09, 0.09, 0.05, 0.10, 0.02, { 0, 0, 2, 0, 1 },
      0, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 4 支 */
    { "Pseudopod Flow", "A stage-2 adaptation that improves armour.",
      38.4, 0.09, 0.07, 0.06, 0.08, 0.01, { 0, 0, 0, 2, 1 },
      0, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 5 支 */
    { "Chloroplast Endosymbiosis", "A stage-2 adaptation that improves speed.",
      39.2, 0.07, 0.08, 0.06, 0.09, 0.02, { 1, 1, 0, 0, 1 },
      0, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 6 支 */
    { "钙质外壳", "A stage-2 adaptation that improves symbiosis.",
      40.0, 0.08, 0.09, 0.07, 0.10, 0.02, { 1, 0, 1, 0, 0 },
      1, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 7 支 */
    { "Vacuole Storage", "A stage-2 adaptation that improves colony coordination.",
      40.8, 0.09, 0.09, 0.05, 0.08, 0.01, { 0, 1, 0, 1, 0 },
      1, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 8 支 */
    { "Mixotrophy", "A stage-2 adaptation that improves storage.",
      41.6, 0.09, 0.07, 0.06, 0.09, 0.02, { 0, 0, 1, 1, 0 },
      1, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 9 支 */
    { "Sexual Cycle", "A stage-2 adaptation that improves defence.",
      42.4, 0.07, 0.08, 0.06, 0.10, 0.02, { 2, 0, 0, 0, 0 },
      2, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 2 · 第 10 支 */
    { "Colonial Glue", "A stage-2 adaptation that improves reproduction.",
      43.2, 0.08, 0.09, 0.07, 0.08, 0.01, { 0, 0, 0, 0, 2 },
      2, 2, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 1 支 */
    { "Collagen Matrix", "A stage-3 adaptation that improves light capture.",
      63.0, 0.08, 0.09, 0.07, 0.10, 0.02, { 2, 0, 0, 0, 1 },
      0, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 2 支 */
    { "Nematocyst", "A stage-3 adaptation that improves chemical energy.",
      64.4, 0.09, 0.10, 0.08, 0.10, 0.02, { 0, 2, 0, 0, 1 },
      0, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 3 支 */
    { "Body Axis", "A stage-3 adaptation that improves detritus recycling.",
      65.8, 0.10, 0.10, 0.06, 0.12, 0.02, { 0, 0, 2, 0, 1 },
      0, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 4 支 */
    { "Gastrulation", "A stage-3 adaptation that improves armour.",
      67.2, 0.11, 0.09, 0.07, 0.10, 0.02, { 0, 0, 0, 2, 1 },
      0, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 5 支 */
    { "Spicule Skeleton", "A stage-3 adaptation that improves speed.",
      68.6, 0.08, 0.09, 0.07, 0.10, 0.02, { 1, 1, 0, 0, 1 },
      0, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 6 支 */
    { "Canal System", "A stage-3 adaptation that improves symbiosis.",
      70.0, 0.09, 0.10, 0.08, 0.12, 0.02, { 1, 0, 1, 0, 0 },
      1, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 7 支 */
    { "Basement Membrane", "A stage-3 adaptation that improves colony coordination.",
      71.4, 0.10, 0.10, 0.06, 0.10, 0.02, { 0, 1, 0, 1, 0 },
      1, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 8 支 */
    { "Stem Cell Pool", "A stage-3 adaptation that improves storage.",
      72.8, 0.11, 0.09, 0.07, 0.10, 0.02, { 0, 0, 1, 1, 0 },
      1, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 9 支 */
    { "Regeneration", "A stage-3 adaptation that improves defence.",
      74.2, 0.08, 0.09, 0.07, 0.12, 0.02, { 2, 0, 0, 0, 0 },
      2, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 3 · 第 10 支 */
    { "Colonial Division", "A stage-3 adaptation that improves reproduction.",
      75.6, 0.09, 0.10, 0.08, 0.10, 0.02, { 0, 0, 0, 0, 2 },
      2, 3, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 1 支 */
    { "Bilateral Symmetry", "A stage-4 adaptation that improves light capture.",
      108.0, 0.10, 0.10, 0.08, 0.11, 0.02, { 2, 0, 0, 0, 1 },
      0, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 2 支 */
    { "Coelom", "A stage-4 adaptation that improves chemical energy.",
      110.4, 0.11, 0.11, 0.09, 0.12, 0.02, { 0, 2, 0, 0, 1 },
      0, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 3 支 */
    { "Circulatory Tube", "A stage-4 adaptation that improves detritus recycling.",
      112.8, 0.12, 0.12, 0.07, 0.13, 0.02, { 0, 0, 2, 0, 1 },
      0, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 4 支 */
    { "Nerve Cord", "A stage-4 adaptation that improves armour.",
      115.2, 0.12, 0.10, 0.08, 0.11, 0.02, { 0, 0, 0, 2, 1 },
      0, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 5 支 */
    { "Gill Slit", "A stage-4 adaptation that improves speed.",
      117.6, 0.10, 0.10, 0.08, 0.12, 0.02, { 1, 1, 0, 0, 1 },
      0, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 6 支 */
    { "Shell Gland", "A stage-4 adaptation that improves symbiosis.",
      120.0, 0.11, 0.11, 0.09, 0.13, 0.02, { 1, 0, 1, 0, 0 },
      1, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 7 支 */
    { "Segmentation", "A stage-4 adaptation that improves colony coordination.",
      122.4, 0.12, 0.12, 0.07, 0.11, 0.02, { 0, 1, 0, 1, 0 },
      1, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 8 支 */
    { "Exoskeleton", "A stage-4 adaptation that improves storage.",
      124.8, 0.12, 0.10, 0.08, 0.12, 0.02, { 0, 0, 1, 1, 0 },
      1, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 9 支 */
    { "Jointed Limb", "A stage-4 adaptation that improves defence.",
      127.2, 0.10, 0.10, 0.08, 0.13, 0.02, { 2, 0, 0, 0, 0 },
      2, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 4 · 第 10 支 */
    { "Filter Feeding", "A stage-4 adaptation that improves reproduction.",
      129.6, 0.11, 0.11, 0.09, 0.11, 0.02, { 0, 0, 0, 0, 2 },
      2, 4, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 1 支 */
    { "Vertebra Column", "A stage-5 adaptation that improves light capture.",
      180.0, 0.11, 0.12, 0.09, 0.12, 0.02, { 2, 0, 0, 0, 1 },
      0, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 2 支 */
    { "Jaw", "A stage-5 adaptation that improves chemical energy.",
      184.0, 0.12, 0.12, 0.10, 0.14, 0.02, { 0, 2, 0, 0, 1 },
      0, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 3 支 */
    { "Swim Bladder", "A stage-5 adaptation that improves detritus recycling.",
      188.0, 0.13, 0.13, 0.08, 0.14, 0.03, { 0, 0, 2, 0, 1 },
      0, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 4 支 */
    { "Lateral Line", "A stage-5 adaptation that improves armour.",
      192.0, 0.14, 0.11, 0.09, 0.12, 0.02, { 0, 0, 0, 2, 1 },
      0, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 5 支 */
    { "Chitin Armor", "A stage-5 adaptation that improves speed.",
      196.0, 0.11, 0.12, 0.09, 0.14, 0.02, { 1, 1, 0, 0, 1 },
      0, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 6 支 */
    { "珊瑚共生", "A stage-5 adaptation that improves symbiosis.",
      200.0, 0.12, 0.12, 0.10, 0.14, 0.03, { 1, 0, 1, 0, 0 },
      1, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 7 支 */
    { "Bivalve Siphon", "A stage-5 adaptation that improves colony coordination.",
      204.0, 0.13, 0.13, 0.08, 0.12, 0.02, { 0, 1, 0, 1, 0 },
      1, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 8 支 */
    { "Cephalopod Jet", "A stage-5 adaptation that improves storage.",
      208.0, 0.14, 0.11, 0.09, 0.14, 0.02, { 0, 0, 1, 1, 0 },
      1, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 9 支 */
    { "Compound Eye", "A stage-5 adaptation that improves defence.",
      212.0, 0.11, 0.12, 0.09, 0.14, 0.03, { 2, 0, 0, 0, 0 },
      2, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 5 · 第 10 支 */
    { "Cambrian Predation", "A stage-5 adaptation that improves reproduction.",
      216.0, 0.12, 0.12, 0.10, 0.12, 0.02, { 0, 0, 0, 0, 2 },
      2, 5, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 1 支 */
    { "Lung", "A stage-6 adaptation that improves light capture.",
      288.0, 0.13, 0.13, 0.10, 0.14, 0.02, { 2, 0, 0, 0, 1 },
      0, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 2 支 */
    { "Tetrapod Limb", "A stage-6 adaptation that improves chemical energy.",
      294.4, 0.14, 0.13, 0.11, 0.15, 0.02, { 0, 2, 0, 0, 1 },
      0, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 3 支 */
    { "Amniotic Egg", "A stage-6 adaptation that improves detritus recycling.",
      300.8, 0.15, 0.14, 0.09, 0.16, 0.03, { 0, 0, 2, 0, 1 },
      0, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 4 支 */
    { "Keratin Scale", "A stage-6 adaptation that improves armour.",
      307.2, 0.15, 0.12, 0.10, 0.14, 0.02, { 0, 0, 0, 2, 1 },
      0, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 5 支 */
    { "Wing Membrane", "A stage-6 adaptation that improves speed.",
      313.6, 0.13, 0.13, 0.10, 0.15, 0.02, { 1, 1, 0, 0, 1 },
      0, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 6 支 */
    { "Seed Coat", "A stage-6 adaptation that improves symbiosis.",
      320.0, 0.14, 0.13, 0.11, 0.16, 0.03, { 1, 0, 1, 0, 0 },
      1, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 7 支 */
    { "Vascular Cambium", "A stage-6 adaptation that improves colony coordination.",
      326.4, 0.15, 0.14, 0.09, 0.14, 0.02, { 0, 1, 0, 1, 0 },
      1, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 8 支 */
    { "Stomata Control", "A stage-6 adaptation that improves storage.",
      332.8, 0.15, 0.12, 0.10, 0.15, 0.02, { 0, 0, 1, 1, 0 },
      1, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 9 支 */
    { "Herbivore Gut", "A stage-6 adaptation that improves defence.",
      339.2, 0.13, 0.13, 0.10, 0.16, 0.03, { 2, 0, 0, 0, 0 },
      2, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 6 · 第 10 支 */
    { "Parental Care", "A stage-6 adaptation that improves reproduction.",
      345.6, 0.14, 0.13, 0.11, 0.14, 0.02, { 0, 0, 0, 0, 2 },
      2, 6, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 1 支 */
    { "Endothermy", "A stage-7 adaptation that improves light capture.",
      450.0, 0.14, 0.14, 0.11, 0.15, 0.02, { 2, 0, 0, 0, 1 },
      0, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 2 支 */
    { "Feather Insulation", "A stage-7 adaptation that improves chemical energy.",
      460.0, 0.15, 0.15, 0.12, 0.17, 0.03, { 0, 2, 0, 0, 1 },
      0, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 3 支 */
    { "Mammary Gland", "A stage-7 adaptation that improves detritus recycling.",
      470.0, 0.16, 0.15, 0.10, 0.17, 0.03, { 0, 0, 2, 0, 1 },
      0, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 4 支 */
    { "Live Birth", "A stage-7 adaptation that improves armour.",
      480.0, 0.17, 0.13, 0.11, 0.15, 0.02, { 0, 0, 0, 2, 1 },
      0, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 5 支 */
    { "Flower Symbiosis", "A stage-7 adaptation that improves speed.",
      490.0, 0.14, 0.14, 0.11, 0.17, 0.03, { 1, 1, 0, 0, 1 },
      0, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 6 支 */
    { "Grass Teeth", "A stage-7 adaptation that improves symbiosis.",
      500.0, 0.15, 0.15, 0.12, 0.17, 0.03, { 1, 0, 1, 0, 0 },
      1, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 7 支 */
    { "Migratory Navigation", "A stage-7 adaptation that improves colony coordination.",
      510.0, 0.16, 0.15, 0.10, 0.15, 0.02, { 0, 1, 0, 1, 0 },
      1, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 8 支 */
    { "Social Roost", "A stage-7 adaptation that improves storage.",
      520.0, 0.17, 0.13, 0.11, 0.17, 0.03, { 0, 0, 1, 1, 0 },
      1, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 9 支 */
    { "Burrowing", "A stage-7 adaptation that improves defence.",
      530.0, 0.14, 0.14, 0.11, 0.17, 0.03, { 2, 0, 0, 0, 0 },
      2, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 7 · 第 10 支 */
    { "Cursorial Leg", "A stage-7 adaptation that improves reproduction.",
      540.0, 0.15, 0.15, 0.12, 0.15, 0.02, { 0, 0, 0, 0, 2 },
      2, 7, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 1 支 */
    { "Agriculture", "A stage-8 adaptation that improves light capture.",
      720.0, 0.16, 0.15, 0.12, 0.17, 0.03, { 2, 0, 0, 0, 1 },
      0, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 2 支 */
    { "Pottery", "A stage-8 adaptation that improves chemical energy.",
      736.0, 0.17, 0.16, 0.13, 0.18, 0.03, { 0, 2, 0, 0, 1 },
      0, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 3 支 */
    { "Metallurgy", "A stage-8 adaptation that improves detritus recycling.",
      752.0, 0.18, 0.16, 0.11, 0.19, 0.03, { 0, 0, 2, 0, 1 },
      0, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 4 支 */
    { "Writing System", "A stage-8 adaptation that improves armour.",
      768.0, 0.18, 0.15, 0.12, 0.17, 0.03, { 0, 0, 0, 2, 1 },
      0, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 5 支 */
    { "Calendar", "A stage-8 adaptation that improves speed.",
      784.0, 0.16, 0.15, 0.12, 0.18, 0.03, { 1, 1, 0, 0, 1 },
      0, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 6 支 */
    { "Currency", "A stage-8 adaptation that improves symbiosis.",
      800.0, 0.17, 0.16, 0.13, 0.19, 0.03, { 1, 0, 1, 0, 0 },
      1, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 7 支 */
    { "Road Network", "A stage-8 adaptation that improves colony coordination.",
      816.0, 0.18, 0.16, 0.11, 0.17, 0.03, { 0, 1, 0, 1, 0 },
      1, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 8 支 */
    { "Siege Engineering", "A stage-8 adaptation that improves storage.",
      832.0, 0.18, 0.15, 0.12, 0.18, 0.03, { 0, 0, 1, 1, 0 },
      1, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 9 支 */
    { "Oral Epic", "A stage-8 adaptation that improves defence.",
      848.0, 0.16, 0.15, 0.12, 0.19, 0.03, { 2, 0, 0, 0, 0 },
      2, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 8 · 第 10 支 */
    { "Law Code", "A stage-8 adaptation that improves reproduction.",
      864.0, 0.17, 0.16, 0.13, 0.17, 0.03, { 0, 0, 0, 0, 2 },
      2, 8, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 1 支 */
    { "Steam Engine", "A stage-9 adaptation that improves light capture.",
      1260.0, 0.18, 0.16, 0.13, 0.18, 0.03, { 2, 0, 0, 0, 1 },
      0, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 2 支 */
    { "Railway", "A stage-9 adaptation that improves chemical energy.",
      1288.0, 0.18, 0.17, 0.14, 0.20, 0.03, { 0, 2, 0, 0, 1 },
      0, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 3 支 */
    { "Telegraph", "A stage-9 adaptation that improves detritus recycling.",
      1316.0, 0.19, 0.18, 0.12, 0.20, 0.03, { 0, 0, 2, 0, 1 },
      0, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 4 支 */
    { "Electric Motor", "A stage-9 adaptation that improves armour.",
      1344.0, 0.20, 0.16, 0.13, 0.18, 0.03, { 0, 0, 0, 2, 1 },
      0, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 5 支 */
    { "Vaccination", "A stage-9 adaptation that improves speed.",
      1372.0, 0.18, 0.16, 0.13, 0.20, 0.03, { 1, 1, 0, 0, 1 },
      0, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 6 支 */
    { "Fertilizer", "A stage-9 adaptation that improves symbiosis.",
      1400.0, 0.18, 0.17, 0.14, 0.20, 0.03, { 1, 0, 1, 0, 0 },
      1, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 7 支 */
    { "Assembly Line", "A stage-9 adaptation that improves colony coordination.",
      1428.0, 0.19, 0.18, 0.12, 0.18, 0.03, { 0, 1, 0, 1, 0 },
      1, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 8 支 */
    { "Radio", "A stage-9 adaptation that improves storage.",
      1456.0, 0.20, 0.16, 0.13, 0.20, 0.03, { 0, 0, 1, 1, 0 },
      1, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 9 支 */
    { "Aviation", "A stage-9 adaptation that improves defence.",
      1484.0, 0.18, 0.16, 0.13, 0.20, 0.03, { 2, 0, 0, 0, 0 },
      2, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 9 · 第 10 支 */
    { "Mass Printing", "A stage-9 adaptation that improves reproduction.",
      1512.0, 0.18, 0.17, 0.14, 0.18, 0.03, { 0, 0, 0, 0, 2 },
      2, 9, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 1 支 */
    { "Ion Drive", "A stage-10 adaptation that improves light capture.",
      2160.0, 0.19, 0.18, 0.14, 0.20, 0.03, { 2, 0, 0, 0, 1 },
      0, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 2 支 */
    { "Closed Life Support", "A stage-10 adaptation that improves chemical energy.",
      2208.0, 0.20, 0.18, 0.15, 0.21, 0.03, { 0, 2, 0, 0, 1 },
      0, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 3 支 */
    { "Asteroid Refining", "A stage-10 adaptation that improves detritus recycling.",
      2256.0, 0.21, 0.19, 0.13, 0.22, 0.04, { 0, 0, 2, 0, 1 },
      0, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 4 支 */
    { "Fusion Reactor", "A stage-10 adaptation that improves armour.",
      2304.0, 0.21, 0.17, 0.14, 0.20, 0.03, { 0, 0, 0, 2, 1 },
      0, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 5 支 */
    { "Space Elevator Cable", "A stage-10 adaptation that improves speed.",
      2352.0, 0.19, 0.18, 0.14, 0.21, 0.03, { 1, 1, 0, 0, 1 },
      0, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 6 支 */
    { "Solar Sail", "A stage-10 adaptation that improves symbiosis.",
      2400.0, 0.20, 0.18, 0.15, 0.22, 0.04, { 1, 0, 1, 0, 0 },
      1, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 7 支 */
    { "Cryo Sleep", "A stage-10 adaptation that improves colony coordination.",
      2448.0, 0.21, 0.19, 0.13, 0.20, 0.03, { 0, 1, 0, 1, 0 },
      1, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 8 支 */
    { "Terraforming Bacteria", "A stage-10 adaptation that improves storage.",
      2496.0, 0.21, 0.17, 0.14, 0.21, 0.03, { 0, 0, 1, 1, 0 },
      1, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 9 支 */
    { "Orbital Ring", "A stage-10 adaptation that improves defence.",
      2544.0, 0.19, 0.18, 0.14, 0.22, 0.04, { 2, 0, 0, 0, 0 },
      2, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 10 · 第 10 支 */
    { "Interstellar Beacon", "A stage-10 adaptation that improves reproduction.",
      2592.0, 0.20, 0.18, 0.15, 0.20, 0.03, { 0, 0, 0, 0, 2 },
      2, 10, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 1 支 */
    { "Neural Interface", "A stage-11 adaptation that improves light capture.",
      3600.0, 0.20, 0.19, 0.15, 0.21, 0.03, { 2, 0, 0, 0, 1 },
      0, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 2 支 */
    { "Whole-Brain Emulation", "A stage-11 adaptation that improves chemical energy.",
      3680.0, 0.21, 0.19, 0.16, 0.22, 0.04, { 0, 2, 0, 0, 1 },
      0, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 3 支 */
    { "Machine Ethics", "A stage-11 adaptation that improves detritus recycling.",
      3760.0, 0.22, 0.20, 0.14, 0.23, 0.04, { 0, 0, 2, 0, 1 },
      0, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 4 支 */
    { "Stellar Lifter", "A stage-11 adaptation that improves armour.",
      3840.0, 0.23, 0.18, 0.15, 0.21, 0.03, { 0, 0, 0, 2, 1 },
      0, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 5 支 */
    { "Matrioshka Shell", "A stage-11 adaptation that improves speed.",
      3920.0, 0.20, 0.19, 0.15, 0.22, 0.04, { 1, 1, 0, 0, 1 },
      0, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 6 支 */
    { "Galactic Relay", "A stage-11 adaptation that improves symbiosis.",
      4000.0, 0.21, 0.19, 0.16, 0.23, 0.04, { 1, 0, 1, 0, 0 },
      1, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 7 支 */
    { "Stellar Engine", "A stage-11 adaptation that improves colony coordination.",
      4080.0, 0.22, 0.20, 0.14, 0.21, 0.03, { 0, 1, 0, 1, 0 },
      1, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 8 支 */
    { "Black Hole Generator", "A stage-11 adaptation that improves storage.",
      4160.0, 0.23, 0.18, 0.15, 0.22, 0.04, { 0, 0, 1, 1, 0 },
      1, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 9 支 */
    { "Quantum Entanglement Net", "A stage-11 adaptation that improves defence.",
      4240.0, 0.20, 0.19, 0.15, 0.23, 0.04, { 2, 0, 0, 0, 0 },
      2, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 11 · 第 10 支 */
    { "Mind Backup", "A stage-11 adaptation that improves reproduction.",
      4320.0, 0.21, 0.19, 0.16, 0.21, 0.03, { 0, 0, 0, 0, 2 },
      2, 11, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 1 支 */
    { "Simulation Ethics", "A stage-12 adaptation that improves light capture.",
      5850.0, 0.22, 0.20, 0.16, 0.23, 0.03, { 2, 0, 0, 0, 1 },
      0, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 2 支 */
    { "Dream Compression", "A stage-12 adaptation that improves chemical energy.",
      5980.0, 0.23, 0.21, 0.17, 0.24, 0.04, { 0, 2, 0, 0, 1 },
      0, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 3 支 */
    { "Memory Crystal", "A stage-12 adaptation that improves detritus recycling.",
      6110.0, 0.24, 0.21, 0.15, 0.25, 0.04, { 0, 0, 2, 0, 1 },
      0, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 4 支 */
    { "Concept Algebra", "A stage-12 adaptation that improves armour.",
      6240.0, 0.24, 0.19, 0.16, 0.23, 0.03, { 0, 0, 0, 2, 1 },
      0, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 5 支 */
    { "Idea Pollination", "A stage-12 adaptation that improves speed.",
      6370.0, 0.22, 0.20, 0.16, 0.24, 0.04, { 1, 1, 0, 0, 1 },
      0, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 6 支 */
    { "Noetic Architecture", "A stage-12 adaptation that improves symbiosis.",
      6500.0, 0.23, 0.21, 0.17, 0.25, 0.04, { 1, 0, 1, 0, 0 },
      1, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 7 支 */
    { "Thought Ecology", "A stage-12 adaptation that improves colony coordination.",
      6630.0, 0.24, 0.21, 0.15, 0.23, 0.03, { 0, 1, 0, 1, 0 },
      1, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 8 支 */
    { "Logic Grafting", "A stage-12 adaptation that improves storage.",
      6760.0, 0.24, 0.19, 0.16, 0.24, 0.04, { 0, 0, 1, 1, 0 },
      1, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 9 支 */
    { "Paradigm Shift", "A stage-12 adaptation that improves defence.",
      6890.0, 0.22, 0.20, 0.16, 0.25, 0.04, { 2, 0, 0, 0, 0 },
      2, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 12 · 第 10 支 */
    { "Cognition Field", "A stage-12 adaptation that improves reproduction.",
      7020.0, 0.23, 0.21, 0.17, 0.23, 0.03, { 0, 0, 0, 0, 2 },
      2, 12, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 1 支 */
    { "Entropy Accounting", "A stage-13 adaptation that improves light capture.",
      9000.0, 0.24, 0.21, 0.17, 0.24, 0.04, { 2, 0, 0, 0, 1 },
      0, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 2 支 */
    { "Multiverse Coupling", "A stage-13 adaptation that improves chemical energy.",
      9200.0, 0.24, 0.22, 0.18, 0.26, 0.04, { 0, 2, 0, 0, 1 },
      0, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 3 支 */
    { "Omega Recursion", "A stage-13 adaptation that improves detritus recycling.",
      9400.0, 0.25, 0.22, 0.16, 0.27, 0.04, { 0, 0, 2, 0, 1 },
      0, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 4 支 */
    { "First-Cause Access", "A stage-13 adaptation that improves armour.",
      9600.0, 0.26, 0.21, 0.17, 0.24, 0.04, { 0, 0, 0, 2, 1 },
      0, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 5 支 */
    { "Observer Collapse", "A stage-13 adaptation that improves speed.",
      9800.0, 0.24, 0.21, 0.17, 0.26, 0.04, { 1, 1, 0, 0, 1 },
      0, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 6 支 */
    { "Time Braiding", "A stage-13 adaptation that improves symbiosis.",
      10000.0, 0.24, 0.22, 0.18, 0.27, 0.04, { 1, 0, 1, 0, 0 },
      1, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 7 支 */
    { "Law Rewriting", "A stage-13 adaptation that improves colony coordination.",
      10200.0, 0.25, 0.22, 0.16, 0.24, 0.04, { 0, 1, 0, 1, 0 },
      1, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 8 支 */
    { "Void Gardening", "A stage-13 adaptation that improves storage.",
      10400.0, 0.26, 0.21, 0.17, 0.26, 0.04, { 0, 0, 1, 1, 0 },
      1, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 9 支 */
    { "Absolute Logic", "A stage-13 adaptation that improves defence.",
      10600.0, 0.24, 0.21, 0.17, 0.27, 0.04, { 2, 0, 0, 0, 0 },
      2, 13, -1, -1, -1, -1 },
    /* 第十五轮：阶段 13 · 第 10 支 */
    { "Final Integration", "A stage-13 adaptation that improves reproduction.",
      10800.0, 0.24, 0.22, 0.18, 0.24, 0.04, { 0, 0, 0, 0, 2 },
      2, 13, -1, -1, -1, -1 },
    /* v14：阶段 1 · 菌绿素质子泵 */
    { "菌绿素质子泵", "用菌绿素把光泵成质子梯度。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 固氮酶 */
    { "固氮酶", "把大气中的氮固定成可用养分。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 快速复制 */
    { "快速复制", "缩短复制周期，DNA 来得更快。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 细胞骨架 */
    { "细胞骨架", "撑起细胞形状，容纳更多个体。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 趋化运动 */
    { "趋化运动", "朝营养梯度主动移动。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 生物膜黏附 */
    { "生物膜黏附", "黏在表面上，形成稳定菌落。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 耐盐调节 */
    { "耐盐调节", "泵出多余盐分，维持渗透平衡。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 耐压膜脂 */
    { "耐压膜脂", "调整膜脂比例，抗住高压低温。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 1, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 硫代谢耦合 */
    { "硫代谢耦合", "把硫氧化与碳固定接成一条链。",
      230.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 1 · 硫粒储存 */
    { "硫粒储存", "把硫化物存成颗粒，缺食时再用。",
      170.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 1, 3, -1, -1, -1 },
    /* v14：阶段 2 · 叶绿体捕光 */
    { "叶绿体捕光", "叠层类囊体提高捕光面积。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 胞外酶分泌 */
    { "胞外酶分泌", "把酶排到体外，先消化再吸收。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 减数分裂 */
    { "减数分裂", "重组基因，提高变异速率。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 钙质外壳 */
    { "壳质沉积", "分泌碳酸钙，撑大个体。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 鞭毛加速 */
    { "鞭毛加速", "加长鞭毛，提高游动速度。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 群体感应 */
    { "阈值传感", "按同伴密度调整生长节奏。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 耐酸泵 */
    { "耐酸泵", "把进入细胞的质子排出去。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 耐氧修复 */
    { "耐氧修复", "修复活性氧造成的损伤。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 1, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 初级内共生 */
    { "初级内共生", "把吞进来的藻留在体内共生。",
      230.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 2 · 藻类碳源 */
    { "藻类碳源", "直接取用共生藻固定的碳。",
      170.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 2, 4, -1, -1, -1 },
    /* v14：阶段 3 · 肌肉收缩 */
    { "肌肉收缩", "肌纤维让取食与移动更省力。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 滤食网 */
    { "滤食网", "纤毛环流把颗粒送进口。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 再生芽 */
    { "再生芽", "断片也能长回完整个体。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 几丁质骨架 */
    { "几丁质骨架", "轻而硬的外骨骼撑起体型。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 变态发育 */
    { "变态发育", "幼虫与成体各占一个生态位。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 群体分工 */
    { "群体分工", "同群个体分担不同职能。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 耐热蛋白 */
    { "耐热蛋白", "热激蛋白防止蛋白聚集。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 1, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 毒腺 */
    { "毒腺", "把毒素存起来，反过来用。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 神经网 */
    { "神经网", "弥散神经网加快整体反应。",
      230.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 3 · 循环系统 */
    { "循环系统", "体液循环把养分送到深处。",
      170.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 3, 5, -1, -1, -1 },
    /* v14：阶段 4 · 封闭循环 */
    { "封闭循环", "封闭血管提高输送效率。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 腐殖消化 */
    { "腐殖消化", "分解难消化的有机碎屑。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 免疫记忆 */
    { "免疫记忆", "记住旧病原，反应更快。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 矿化骨骼 */
    { "矿化骨骼", "沉积矿物，支撑更大身体。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 幼虫扩散 */
    { "幼虫扩散", "幼体随水流寻找新栖地。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 休眠卵 */
    { "休眠卵", "恶劣季节里暂停发育。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 耐寒脂 */
    { "耐寒脂", "不饱和脂保持膜流动性。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 1, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 排毒肾 */
    { "排毒肾", "过滤并排出体内毒素。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 共生菌群 */
    { "共生菌群", "肠道菌群帮助分解食物。",
      230.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 4 · 内分泌 */
    { "内分泌", "激素协调生长与繁殖。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.010, { 0, 0, 0, 0, 0 },
      0, 4, 6, -1, -1, -1 },
    /* v14：阶段 5 · 高效鳃 */
    { "高效鳃", "逆流交换提高取氧效率。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 沉积取食 */
    { "沉积取食", "从泥沙里筛出有机质。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 繁殖策略 */
    { "繁殖策略", "按环境调整产卵数量。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 甲壳增厚 */
    { "甲壳增厚", "加厚外壳，减少被捕食。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 群游协同 */
    { "群游协同", "成群移动降低能耗。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 洄游本能 */
    { "洄游本能", "按季节回到繁殖地。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 渗透调节 */
    { "克盐腺", "在盐度变化中维持体液平衡。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 耐低氧 */
    { "耐低氧", "低氧时降低代谢消耗。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 1, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 珊瑚共生 */
    { "礁居合伙", "与光合伙伴交换能量。",
      230.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 5 · 甲壳共生 */
    { "甲壳共生", "共生体共同加固外壳。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 5, 7, -1, -1, -1 },
    /* v14：阶段 6 · 四腔心 */
    { "四腔心", "双循环提高供氧能力。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 木质素酶 */
    { "木质素酶", "分解木质素，吃上树干。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 亲子投资 */
    { "亲子投资", "少量后代，更高存活率。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 内骨骼 */
    { "内骨骼", "内部骨架支撑更大的体型。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 变态激素 */
    { "变态激素", "激素精确控制发育节点。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 社会分工 */
    { "社会分工", "育幼、觅食、防御各司其职。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 耐旱角质 */
    { "耐旱角质", "角质层减少水分散失。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 1, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 耐硫呼吸 */
    { "耐硫呼吸", "用硫代替氧完成呼吸。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 1 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 菌根联盟 */
    { "菌根联盟", "根系与真菌交换养分。",
      230.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 6 · 昆虫授粉 */
    { "昆虫授粉", "花与传粉者互相成全。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.010, { 0, 0, 0, 0, 0 },
      0, 6, 8, -1, -1, -1 },
    /* v14：阶段 7 · 恒温代谢 */
    { "恒温代谢", "稳定体温，扩大活动范围。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 种子储备 */
    { "种子储备", "种子储存养分，等待萌发。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 性选择 */
    { "性选择", "择偶偏好加速特征分化。",
      230.0, 0.000, 0.000, 0.120, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 大型化 */
    { "大型化", "更大的体型减少天敌。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 育幼行为 */
    { "育幼行为", "亲代照顾提高幼体成活。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 迁徙路线 */
    { "迁徙路线", "记住路线，按季迁移。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 耐寒被毛 */
    { "耐寒被毛", "绒毛与脂肪层抵御严寒。",
      170.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 0, 1, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 耐热散热 */
    { "耐热散热", "散热结构应对高温。",
      200.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 1, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 花蜜契约 */
    { "花蜜契约", "用花蜜换取传粉服务。",
      230.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 7 · 群体防御 */
    { "群体防御", "群体协同驱赶捕食者。",
      170.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 7, 9, -1, -1, -1 },
    /* v14：阶段 12 · 星光收割 */
    { "星光收割", "直接收割恒星风的能量。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 12, 13, -1, -1, -1 },
    /* v14：阶段 12 · 概念穹顶 */
    { "概念穹顶", "用概念结构撑起更大的城。",
      200.0, 0.000, 0.000, 0.000, 0.057, 0.000, { 0, 0, 0, 0, 0 },
      0, 12, 13, -1, -1, -1 },
    /* v14：阶段 12 · 记忆繁殖 */
    { "记忆繁殖", "用记忆复制替代肉体繁殖。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.030, { 0, 0, 0, 0, 0 },
      0, 12, 13, -1, -1, -1 },
    /* v14：阶段 12 · 概念锚定 */
    { "概念锚定", "把抽象结构锚定成物质。",
      170.0, 0.000, 0.050, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 12, 13, -1, -1, -1 },
    /* v14：阶段 13 · 熵差引擎 */
    { "熵差引擎", "以熵差为动力来源。",
      170.0, 0.155, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 13, 13, -1, -1, -1 },
    /* v14：阶段 13 · 虚空沉积 */
    { "虚空沉积", "从真空涨落中沉积物质。",
      200.0, 0.000, 0.150, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 13, 13, -1, -1, -1 },
    /* v14：阶段 13 · 法则免疫 */
    { "法则免疫", "改写局部法则以抵抗伤害。",
      230.0, 0.000, 0.000, 0.000, 0.000, 0.000, { 1, 0, 0, 0, 0 },
      0, 13, 13, -1, -1, -1 },
    /* v14：阶段 13 · 终局共鸣 */
    { "终局共鸣", "与所有分支共鸣，共享产出。",
      170.0, 0.052, 0.000, 0.000, 0.000, 0.000, { 0, 0, 0, 0, 0 },
      0, 13, 13, -1, -1, -1 },
};

/* 突变共振：同一谱系同时拥有两个突变时解锁的构筑加成 */
static const MutationSynergyDef k_synergies[] = {
    { "藻席", "光合作用 + 细胞壁：黏附成席，截留光。",
      MUTATION_PHOTOSYNTHESIS, MUTATION_CELL_WALL,
      0.0, SYNERGY_ALGAL_MAT_BIOMASS, 0.0, 0.0, 0.0, { 0, 0, 1, 0, 0 } },
    { "热泉席", "化学合成 + 耐热性：在灼热岩石上生存。",
      MUTATION_CHEMOSYNTHESIS, MUTATION_HEAT_RESISTANCE,
      0.0, 0.0, 0.0, 0.0, SYNERGY_VENT_MAT_GROWTH, { 1, 0, 0, 0, 0 } },
    { "真核引擎", "细胞核 + 线粒体：区室化的动力。",
      MUTATION_NUCLEUS, MUTATION_MITOCHONDRIA,
      SYNERGY_EUKARYOTIC_ENGINE_ATP, 0.0, 0.0, 0.0, 0.0, { 0, 0, 0, 0, 0 } },
    { "解毒组织", "多细胞化 + 耐毒性：过滤毒素的组织。",
      MUTATION_MULTICELLULARITY, MUTATION_TOXIN_RESISTANCE,
      0.0, 0.0, 0.0, SYNERGY_DETOX_TISSUE_CAP, 0.0, { 0, 0, 0, 0, 2 } },
    { "耐热酶", "耐热 + 耐寒：处处可用的酶。",
      MUTATION_HEAT_RESISTANCE, MUTATION_COLD_RESISTANCE,
      0.0, 0.0, 0.0, 0.0, 0.0, { 1, 1, 0, 0, 0 } },
    { "分解循环", "分解酶 + 氮感知：碎屑喂养群落。",
      MUTATION_DECOMPOSER_ENZYMES, MUTATION_NITROGEN_SENSE,
      0.0, SYNERGY_DECOMPOSER_BIOMASS, SYNERGY_DECOMPOSER_DNA, 0.0, 0.0, { 0, 0, 0, 0, 1 } },
    { "珊瑚全共生体", "光合共生 + 几丁质壁：微缩的礁石。",
      MUTATION_PHOTOSYMBIOSIS, MUTATION_CHITIN_WALL,
      SYNERGY_CORAL_ATP, 0.0, 0.0, SYNERGY_CORAL_CAP, 0.0, { 0, 1, 0, 0, 0 } },
    { "林地", "菌根共生 + 分解酶：活的土壤。",
      MUTATION_MYCORRHIZAL_SYMBIOSIS, MUTATION_DECOMPOSER_ENZYMES,
      0.0, SYNERGY_FOREST_BIOMASS, SYNERGY_FOREST_DNA, 0.0, 0.0, { 0, 0, 0, 0, 1 } },
    { "礁石引擎", "礁石建筑 + 光合共生：自我建造的礁石。",
      MUTATION_REEF_ARCHITECTURE, MUTATION_PHOTOSYMBIOSIS,
      SYNERGY_REEF_ATP, 0.0, 0.0, SYNERGY_REEF_CAP, 0.0, { 0, 0, 1, 0, 0 } },
    { "智慧圈", "抽象思维 + 信号识读：共享的行星心智。",
      MUTATION_ABSTRACT_THOUGHT, MUTATION_SIGNAL_LITERACY,
      SYNERGY_NOOSPHERE_ATP, 0.0, SYNERGY_NOOSPHERE_DNA, 0.0, 0.0, { 0, 0, 0, 1, 0 } },
    { "全球网络", "语言 + 城市化：全球规模的分工。",
      MUTATION_LANGUAGE, MUTATION_URBANIZATION,
      0.0, SYNERGY_GLOBAL_NETWORK_BIOMASS, SYNERGY_GLOBAL_NETWORK_DNA, 0.0, 0.0,
      { 0, 0, 0, 0, 1 } },
    { "Dyson Swarm", "Rocketry + Orbital Habitats: industry wraps the star.",
      MUTATION_ROCKETRY, MUTATION_ORBITAL_HABITATS,
      SYNERGY_DYSON_ATP, 0.0, 0.0, SYNERGY_DYSON_CAP, 0.0, { 0, 0, 0, 1, 0 } },
    /* 第十三轮：三条新构筑的共振 */
    { "Photonic Mat", "Photosymbiosis + Photonic Skin: a light-harvesting mat.",
      MUTATION_PHOTOSYMBIOSIS, MUTATION_PHOTONIC_SKIN,
      SYNERGY_PHOTONIC_ATP, 0.0, 0.0, SYNERGY_PHOTONIC_CAP, 0.0, { 0, 0, -1, 0, 0 } },
    { "Vent Thermals", "Extremozyme Cocktail + Sulfur Metabolism: a vent-fed swarm.",
      MUTATION_EXTREMOZYME_COCKTAIL, MUTATION_SULFUR_METABOLISM,
      0.0, SYNERGY_VENT_BIOMASS, 0.0, 0.0, SYNERGY_VENT_GROWTH, { 1, 0, 0, 0, 1 } },
    { "Chitin Architecture", "Chitin Wall + Chitin Scaffold: a reef that builds itself.",
      MUTATION_CHITIN_WALL, MUTATION_CHITIN_SCAFFOLD,
      0.0, 0.0, 0.0, SYNERGY_CHITIN_CAP, SYNERGY_CHITIN_GROWTH, { 0, 1, 0, 0, 0 } },
    /* 第十四轮：五条新共振 */
    { "Thermo Acid Loop", "Heat Resistance + Thermophilic Enzymes: life on hot rock.",
      MUTATION_HEAT_RESISTANCE, MUTATION_THERMOPHILIC_ENZYMES,
      0.0, SYNERGY_THERMO_BIOMASS, 0.0, 0.0, 0.0, { 0, 0, 0, 0, 1 } },
    { "Nitrogen Cycle", "Nitrogen Sense + Nitroplast: a closed nutrient loop.",
      MUTATION_NITROGEN_SENSE, MUTATION_NITROPLAST,
      0.0, SYNERGY_NITROGEN_BIOMASS, SYNERGY_NITROGEN_DNA, 0.0, 0.0, { 0, 0, 0, 0, 0 } },
    { "Silica Lattice", "Chitin Wall + Silica Shell: an armoured glass frame.",
      MUTATION_CHITIN_WALL, MUTATION_SILICA_SHELL,
      0.0, 0.0, 0.0, SYNERGY_SILICA_CAP, 0.0, { 0, 1, 0, 0, 0 } },
    { "Deep Signal", "Neural Signaling + Echolocation: a mind that hears the dark.",
      MUTATION_NEURAL_SIGNALING, MUTATION_ECHOLOCATION,
      SYNERGY_DEEP_SIGNAL_ATP, 0.0, SYNERGY_DEEP_SIGNAL_DNA, 0.0, 0.0, { 0, 0, 0, 1, 0 } },
    { "Cosmic Mind", "Omega Point + Cosmic Awareness: the process sees itself.",
      MUTATION_OMEGA_POINT, MUTATION_COSMIC_AWARENESS,
      SYNERGY_COSMIC_MIND_ATP, 0.0, 0.0, SYNERGY_COSMIC_MIND_CAP, 0.0, { 1, 1, 1, 1, 1 } },
    { "硫循环闭环", "硫氧化与硫储存互相补给。",
      MUTATION_V14_P1_8, MUTATION_V14_P1_9,
      0.060, 0.060, 0.0, 0.0, 0.000, { 1, 0, 0, 0, 0 } },
    { "光合内共生", "共生藻供糖，宿主供保护。",
      MUTATION_V14_P2_8, MUTATION_V14_P2_9,
      0.060, 0.060, 0.0, 0.0, 0.000, { 1, 0, 0, 0, 0 } },
    { "神经循环", "反应与输送彼此加速。",
      MUTATION_V14_P3_8, MUTATION_V14_P3_9,
      0.050, 0.050, 0.0, 0.0, 0.020, { 1, 0, 0, 0, 0 } },
    { "菌群调控", "肠道菌群与激素协同。",
      MUTATION_V14_P4_8, MUTATION_V14_P4_9,
      0.000, 0.060, 0.0, 0.0, 0.030, { 0, 0, 0, 0, 1 } },
    { "礁体互利", "共生伙伴共同加固群体。",
      MUTATION_V14_P5_8, MUTATION_V14_P5_9,
      0.050, 0.050, 0.0, 0.0, 0.000, { 0, 1, 0, 0, 0 } },
    { "陆地联盟", "地下与空中的双重合作。",
      MUTATION_V14_P6_8, MUTATION_V14_P6_9,
      0.000, 0.060, 0.0, 0.0, 0.040, { 1, 0, 0, 0, 0 } },
    { "群体契约", "用资源换协同防御。",
      MUTATION_V14_P7_8, MUTATION_V14_P7_9,
      0.040, 0.000, 0.0, 0.0, 0.050, { 0, 0, 0, 0, 1 } },
    { "概念闭环", "记忆落地，概念自我复制。",
      MUTATION_V14_P12_3, MUTATION_V14_P12_2,
      0.050, 0.050, 0.0, 0.0, 0.000, { 1, 0, 0, 0, 0 } },
    { "终局引擎", "共鸣驱动熵差，熵差反哺共鸣。",
      MUTATION_V14_P13_3, MUTATION_V14_P13_0,
      0.070, 0.000, 0.0, 0.0, 0.000, { 1, 0, 0, 0, 0 } },
};

#define SYNERGY_COUNT ((int)(sizeof(k_synergies) / sizeof(k_synergies[0])))

/* 第十轮：早期专属突变的“晚期补课”加价表。
 * 这些突变取消 max_phase 后仍可购买，但阶段达到 from_phase 起价格 ×multiplier。 */
typedef struct {
    int mutation_id;
    int from_phase;
    double multiplier;
} LateMutationPenalty;

static const LateMutationPenalty k_late_penalties[] = {
    { MUTATION_PHOTOSYNTHESIS, 2, LATE_MUTATION_COST_MULTIPLIER },
    { MUTATION_CHEMOSYNTHESIS, 2, LATE_MUTATION_COST_MULTIPLIER },
};

#define LATE_PENALTY_COUNT ((int)(sizeof(k_late_penalties) / sizeof(k_late_penalties[0])))

static double late_mutation_multiplier(int mutation_id, int phase)
{
    for (int i = 0; i < LATE_PENALTY_COUNT; ++i) {
        if (k_late_penalties[i].mutation_id == mutation_id &&
            phase >= k_late_penalties[i].from_phase) {
            return k_late_penalties[i].multiplier;
        }
    }
    return 1.0;
}

/* 第十五轮：进化商店分段提价。按突变自身可购买阶段取倍率。 */
static double mutation_phase_band(int phase)
{
    if (phase >= MUTATION_COST_BAND_LATE_PHASE) {
        return MUTATION_COST_BAND_LATE;
    }
    if (phase >= MUTATION_COST_BAND_MID_PHASE) {
        return MUTATION_COST_BAND_MID;
    }
    return MUTATION_COST_BAND_EARLY;
}

/* v14 E2：本纪元已购突变总数（三个槽位合计，同一突变在不同物种上各算一张）。
 * 用“已购张数”而不是“池子规模”做指数，内容从 204 涨到 282 也不会改变定价。
 * 指数按方案原文取“全部已购张数”；自动策略只买分化前置后，纪元 3 的张数落在
 * 十几张，1.12^k 收敛在 5–6 倍，不会像扫货时代那样失控。 */
static int run_mutations_owned(const GameState *game)
{
    int owned = 0;
    for (int slot = 0; slot < game->run.active_species_count; ++slot) {
        for (int id = 0; id < MUTATION_COUNT; ++id) {
            if (game->run.active_species[slot].mutations[id]) ++owned;
        }
    }
    return owned;
}

/* v16 F2：给自动策略用的只读计数（本纪元已购张数，三槽合计） */
int evolution_mutations_owned(const GameState *game)
{
    return run_mutations_owned(game);
}

double evolution_mutation_atp_cost(const GameState *game, int mutation_id)
{
    const MutationDef *def = mutation_get(mutation_id);
    if (!def || def->min_phase < MUTATION_ATP_MIN_PHASE) {
        return 0.0;
    }
    /* 突变门票：第 k+1 张 = 10 s × 1.12^k 的主谱系 ATP 产率，
     * k 只数门票卡；地板为 3 秒产率（随收入缩放，不用固定 1e7）。 */
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    /* v14 E1/E2：第 k+1 张 = 10 s × 1.12^k，k 为本纪元已购张数。
     * 等比数列自己收敛到 12–16 张（见 data/balance.h 注释），不需要实测调参。 */
    /* v19 D1：k 只数门票卡。v16 用全部已购张数，买属性卡会把主链门票一起推贵，
     * 结果 F2 恢复属性卡后阶段 12 抵达从 81% 掉到 37%。 */
    double cost = atp_rate * MUTATION_ATP_SECONDS *
                  pow(MUTATION_TICKET_GROWTH, (double)evolution_gate_mutations_owned(game));
    /* v10：地板必须是“随收入缩放”的相对值。固定的 1e7 在收入压缩后等于
     * 永远买不起的门票（实测纪元 2 所有 run 卡在阶段 8）。这里改成至少 3 秒产率。 */
    double floor_cost = atp_rate * 3.0;
    if (cost < floor_cost) {
        cost = floor_cost;
    }
    return ceil(cost);
}

/* 第十三轮：少数突变直接加成理念产出。单独成表，避免改动 MutationDef 的
 * 公开结构（A/C 已按旧字段读取）。 */
typedef struct {
    int mutation_id;
    double knowledge_bonus;
} KnowledgeMutation;

static const KnowledgeMutation k_knowledge_mutations[] = {
    { MUTATION_COLLECTIVE_MEMORY, 0.30 },
    { MUTATION_SYMBIOTIC_COGNITION, 0.20 },
    { MUTATION_DEEP_TIME_ARCHIVE, 0.20 },
    /* 第十四轮：高阶认知突变同样直接加理念 */
    { MUTATION_QUANTUM_COGNITION, 0.30 },
    { MUTATION_COSMIC_AWARENESS, 0.30 },
    { MUTATION_MULTIVERSE_TUNING, 0.20 },
    { MUTATION_ENTROPY_REVERSAL, 0.20 },
};

#define KNOWLEDGE_MUTATION_COUNT \
    ((int)(sizeof(k_knowledge_mutations) / sizeof(k_knowledge_mutations[0])))

double evolution_mutation_knowledge_bonus(int mutation_id)
{
    for (int i = 0; i < KNOWLEDGE_MUTATION_COUNT; ++i) {
        if (k_knowledge_mutations[i].mutation_id == mutation_id) {
            return k_knowledge_mutations[i].knowledge_bonus;
        }
    }
    return 0.0;
}

static bool valid_slot(const GameState *game, int slot)
{
    return slot >= 0 && slot < MAX_ACTIVE_SPECIES && slot < game->run.active_species_count;
}

static const SpeciesState *slot_species(const GameState *game, int slot)
{
    return valid_slot(game, slot) ? &game->run.active_species[slot] : 0;
}

const MutationDef *mutation_get(int mutation_id)
{
    if (mutation_id < 0 || mutation_id >= MUTATION_COUNT) {
        return 0;
    }
    return &k_mutations[mutation_id];
}

int evolution_synergy_count(void)
{
    return SYNERGY_COUNT;
}

const MutationSynergyDef *evolution_synergy_get(int index)
{
    return index >= 0 && index < SYNERGY_COUNT ? &k_synergies[index] : 0;
}

bool evolution_synergy_active(const GameState *game, int species_slot, int synergy_index)
{
    const SpeciesState *species = slot_species(game, species_slot);
    const MutationSynergyDef *synergy = evolution_synergy_get(synergy_index);
    if (!species || !synergy) {
        return false;
    }
    return species->mutations[synergy->mutation_a] && species->mutations[synergy->mutation_b];
}

int evolution_active_synergy_count(const GameState *game, int species_slot)
{
    int count = 0;
    for (int i = 0; i < SYNERGY_COUNT; ++i) {
        if (evolution_synergy_active(game, species_slot, i)) {
            ++count;
        }
    }
    return count;
}

void evolution_synergy_bonuses(const GameState *game, int species_slot, double *atp_multiplier,
                               double *biomass_multiplier, double *dna_multiplier,
                               double *cap_multiplier, double *growth_multiplier,
                               int *trait_bonus)
{
    double atp = 1.0;
    double biomass = 1.0;
    double dna = 1.0;
    double cap = 1.0;
    double growth = 1.0;
    int traits[TRAIT_COUNT] = { 0, 0, 0, 0, 0 };

    for (int i = 0; i < SYNERGY_COUNT; ++i) {
        if (!evolution_synergy_active(game, species_slot, i)) {
            continue;
        }
        const MutationSynergyDef *synergy = &k_synergies[i];
        atp *= 1.0 + synergy->atp_bonus;
        biomass *= 1.0 + synergy->biomass_bonus;
        dna *= 1.0 + synergy->dna_bonus;
        cap *= 1.0 + synergy->cap_bonus;
        growth *= 1.0 + synergy->growth_bonus;
        for (int t = 0; t < TRAIT_COUNT; ++t) {
            traits[t] += synergy->trait_bonus[t];
        }
    }

    /* v14 E10：支线物种的共振乘算减半（乘数开方），防止 156 条支线靠共振点火。 */
    const SpeciesState *owner =
        game && species_slot >= 0 && species_slot < game->run.active_species_count
            ? &game->run.active_species[species_slot] : 0;
    if (owner && owner->species_id >= SPECIES_V14_P1_0
        && !species_is_mainline(owner->species_id)) {
        atp = sqrt(atp);
        biomass = sqrt(biomass);
        dna = sqrt(dna);
        cap = sqrt(cap);
        growth = sqrt(growth);
    }

    if (atp_multiplier) {
        *atp_multiplier = atp;
    }
    if (biomass_multiplier) {
        *biomass_multiplier = biomass;
    }
    if (dna_multiplier) {
        *dna_multiplier = dna;
    }
    if (cap_multiplier) {
        *cap_multiplier = cap;
    }
    if (growth_multiplier) {
        *growth_multiplier = growth;
    }
    if (trait_bonus) {
        for (int t = 0; t < TRAIT_COUNT; ++t) {
            trait_bonus[t] = traits[t];
        }
    }
}

int evolution_max_speciation_slots(const GameState *game)
{
    return legacy_active_species_slots(&game->legacy);
}

int evolution_main_slot(const GameState *game)
{
    for (int i = 0; i < game->run.active_species_count && i < MAX_ACTIVE_SPECIES; ++i) {
        if (game->run.active_species[i].is_main_lineage) {
            return i;
        }
    }
    return game->run.active_species_count > 0 ? 0 : -1;
}

int evolution_main_stage(const GameState *game)
{
    int slot = evolution_main_slot(game);
    const SpeciesState *species = slot_species(game, slot);
    return species ? species_phase(species->species_id) : 0;
}

int evolution_era_stage_cap(const GameState *game)
{
    if (game->run.era <= 1) {
        return ERA_STAGE_CAP_1;
    }
    if (game->run.era == 2) {
        return ERA_STAGE_CAP_2;
    }
    return ERA_STAGE_CAP_3;
}

double evolution_speciation_cost(const GameState *game, int target_species_id)
{
    int phase = species_phase(target_species_id);
    /* v10：地板也随阶段压缩；阶段 ≤1 用更大的地板，把“首分化”拉到 150–210 s，
     * 同时不拖慢阶段 2 之后的时间本位节奏。 */
    double floor_mult = phase <= 1 ? SPECIATION_EARLY_FLOOR_SCALE : SPECIATION_FLOOR_SCALE;
    double base = species_base_speciation_cost(target_species_id) * floor_mult *
                  pow(PHASE_RATE_COMPRESSION, (double)phase);
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    double seconds = SPECIATION_TICKET_SECONDS;
    for (int p = 0; p < phase; ++p) {
        /* v10：阶段 8 之后改用更陡的增长——早期要给“8 个阶段”留时间，
         * 后期要让阶段 12/13 真正稀缺（实测旧曲线 era3 有 35% 冲到 13）。 */
        seconds *= p < 8 ? SPECIATION_TICKET_PHASE_GROWTH
                         : SPECIATION_TICKET_LATE_GROWTH;
    }
    if (phase >= SPECIATION_HARD_WALL_PHASE) {
        seconds *= SPECIATION_HARD_WALL_MULT;
    }
    /* v10 收口：阶段 12 单独溢价——让 11→12 也成为一次取舍（验收 55–80% 抵达率） */
    if (phase == 12) {
        seconds *= SPECIATION_PHASE12_MULT;
    }
    /* v14 E7：纪元 2 唯一的阻力——纪元 1 要留给首分化，纪元 3 已有 hard wall。 */
    if (game->run.era == 2) {
        seconds *= SPECIATION_ERA2_MULT;
    }
    double ticket = seconds * biomass_rate;
    double cost = ticket > base ? ticket : base;
    /* v14 E9：支线（非主线节点）门票 ×1.25。支线是额外收益，必须付溢价，
     * 否则玩家只会选支线、不选主链。 */
    if (target_species_id >= SPECIES_V14_P1_0 && !species_is_mainline(target_species_id)) {
        cost *= SPECIATION_BRANCH_MULT;
    }
    double discount = legacy_speciation_discount(&game->legacy);
    return floor(cost * (1.0 - discount));
}

/* ---------------- 突变约束 ---------------- */

static bool species_owns(const SpeciesState *species, int mutation_id)
{
    return mutation_id >= 0 && mutation_id < MUTATION_COUNT && species->mutations[mutation_id];
}

static bool mutation_legacy_requirement_met(const GameState *game, const MutationDef *def)
{
    if (def->requires_branch < 0) {
        return true;
    }
    if (def->requires_branch >= 4) {
        return false;
    }
    return game->legacy.levels[def->requires_branch] >= def->requires_level;
}

/* v14 共享基因组：额外分支与主谱系同源，主谱系已购的突变对支线同样有效。
 * 只用于“是否满足分化前置 / 是否还能再买”的判定，不改写 SpeciesState.mutations，
 * 因此存档布局不变，也不会让支线重复买同一张卡。 */
bool evolution_slot_owns_mutation(const GameState *game, int species_slot, int mutation_id)
{
    if (!game || mutation_id < 0 || mutation_id >= MUTATION_COUNT) {
        return false;
    }
    if (!valid_slot(game, species_slot)) {
        return false;
    }
    const SpeciesState *species = &game->run.active_species[species_slot];
    if (species_owns(species, mutation_id)) {
        return true;
    }
    if (species->is_main_lineage) {
        return false;
    }
    int main_slot = evolution_main_slot(game);
    if (main_slot < 0 || main_slot == species_slot) {
        return false;
    }
    return game->run.active_species[main_slot].mutations[mutation_id];
}

bool evolution_mutation_available(const GameState *game, int species_slot, int mutation_id)
{
    const SpeciesState *species = slot_species(game, species_slot);
    const MutationDef *def = mutation_get(mutation_id);
    if (!species || !def) {
        return false;
    }
    if (evolution_slot_owns_mutation(game, species_slot, mutation_id)) {
        return false;
    }
    int phase = species_phase(species->species_id);
    if (phase < def->min_phase) {
        return false;
    }
    if (def->max_phase >= 0 && phase > def->max_phase) {
        return false;
    }
    if (def->requires_mutation >= 0 &&
        !evolution_slot_owns_mutation(game, species_slot, def->requires_mutation)) {
        return false;
    }
    return mutation_legacy_requirement_met(game, def);
}

/* 第十一轮：被任一物种的分化前置引用的突变视为“必需”。
 * 只有必需突变进入 1.46 成本链，可选突变独立定价，避免买一个可选就把整条链拖贵。
 * 第十五轮：公开只读查询，供演示策略区分“门票”和“纯属性突变”。 */
/* v19 D1：门票卡静态掩码。启动时遍历 264 个物种，把「被任一物种 required 引用」
 * 的 mutation 置位，之后 is_required 与门票计数都走这张表，不再每次扫 264×4。
 * 妥协说明：掩码用「任一物种 required」而不是「主链物种 required」——主链是运行时概念
 * （is_main_lineage 挂在 slot 上），物种表里没有静态标记；而支线 required 由于共享基因组
 * 本来就不需要购买，极少进入已购列表，对结果没有影响。 */
static bool g_gate_mask[MUTATION_COUNT];
static bool g_gate_mask_ready = false;

static void build_gate_mask(void)
{
    if (g_gate_mask_ready) {
        return;
    }
    for (int species_id = 0; species_id < SPECIES_COUNT; ++species_id) {
        int required[4];
        int count = species_required_mutations(species_id, required, 4);
        for (int i = 0; i < count; ++i) {
            if (required[i] >= 0 && required[i] < MUTATION_COUNT) {
                g_gate_mask[required[i]] = true;
            }
        }
    }
    g_gate_mask_ready = true;
}

bool evolution_mutation_is_required(int mutation_id)
{
    if (mutation_id < 0 || mutation_id >= MUTATION_COUNT) {
        return false;
    }
    build_gate_mask();
    return g_gate_mask[mutation_id];
}

int evolution_gate_mask_size(void)
{
    build_gate_mask();
    int count = 0;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (g_gate_mask[id]) {
            ++count;
        }
    }
    return count;
}

/* v19 D1：门票卡的已购张数（k）。run_mutations_owned 的语义不动（F2 自限与报告在用）。 */
int evolution_gate_mutations_owned(const GameState *game)
{
    build_gate_mask();
    /* 只数主谱系槽位：支线槽位在分化时会继承一份突变数组，逐槽相加会把同一张卡
     * 数成两三张（实测 19 vs 主链 13），而门票链收敛的对象是“玩家已经买了多少张”。 */
    int slot = evolution_main_slot(game);
    if (slot < 0) {
        return 0;
    }
    int owned = 0;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (game->run.active_species[slot].mutations[id] && g_gate_mask[id]) {
            ++owned;
        }
    }
    return owned;
}

/* 第十五轮：成本链只看“下一个物种还缺多少前置”。
 * 204 个突变里 130 个是侧支门票；若把它们都算进 owned 计数，
 * 买一个旁支就会把主线价格指数推高。改为按首个子物种的前置计数，
 * growth 最多 1.42^4，侧支不再污染主线定价。 */
/* v19 D9：缓存 (物种, 已拥有前置位掩码) → 缺几张。
 * 每条突变算价都会调它，而它每次都要 species_children 扫一遍分化规则表；
 * F1 让候选池涨到 200+ 条后，这里成了探索模式的主要开销。键只有 264×16 种，安全。 */
static int required_mutation_count(const SpeciesState *species)
{
    static int cache[SPECIES_COUNT][16];
    static bool ready[SPECIES_COUNT];
    int children[SPECIES_COUNT];
    int child_count = species_children(species->species_id, children, SPECIES_COUNT);
    if (child_count <= 0) {
        return 0;
    }
    int required[4];
    int required_count = species_required_mutations(children[0], required, 4);
    int mask = 0;
    for (int i = 0; i < required_count; ++i) {
        if (species->mutations[required[i]]) {
            mask |= 1 << i;
        }
    }
    if (!ready[species->species_id]) {
        for (int m = 0; m < 16; ++m) {
            int count = 0;
            for (int i = 0; i < required_count; ++i) {
                if (m & (1 << i)) {
                    ++count;
                }
            }
            cache[species->species_id][m] = count;
        }
        ready[species->species_id] = true;
    }
    return cache[species->species_id][mask];
}

double evolution_mutation_cost_for_slot(const GameState *game, int species_slot, int mutation_id)
{
    const MutationDef *def = mutation_get(mutation_id);
    if (!def) {
        return 0.0;
    }
    double discount = legacy_mutation_discount(&game->legacy);
    double base_cost = def->base_dna_cost;
    if (mutation_id >= MUTATION_CELL_DIFFERENTIATION) {
        base_cost *= EXPANSION_MUTATION_COST_SCALE;
    }
    /* 第十五轮：按突变可购买阶段分段提价 */
    base_cost *= mutation_phase_band(def->min_phase);
    int phase = 0;
    double growth = 1.0;
    double first_discount = 1.0;
    if (valid_slot(game, species_slot)) {
        const SpeciesState *species = &game->run.active_species[species_slot];
        phase = species_phase(species->species_id);
        if (evolution_mutation_is_required(mutation_id)) {
            growth = pow(MUTATION_COST_GROWTH, required_mutation_count(species));
        }
        /* 第十二轮：尚未拥有任何突变时，首个突变 6 折 */
        bool owns_any = false;
        for (int id = 0; id < MUTATION_COUNT; ++id) {
            if (species->mutations[id]) {
                owns_any = true;
                break;
            }
        }
        if (!owns_any) {
            first_discount = 1.0 - FIRST_MUTATION_DISCOUNT;
        }
    }
    /* 第十轮：基价随阶段缩放（早便宜、晚贵），并叠加晚期补课加价。
     * 核价时必须记住三条事实，否则会系统性高估或错位：
     * 1. mutation_id >= MUTATION_CELL_DIFFERENTIATION 的基价已乘 0.70（EXPANSION_MUTATION_COST_SCALE），
     *    漏乘会把新增内容的价格高估约 43%。
     * 2. late_mutation_multiplier 只对光合/化学合成（id 1、2）且 phase >= 2 生效，与本轮阶段 9+ 无关。
     * 3. required_mutation_count 是“下一子物种所需前置里已拥有的数量 0–4”，与上面的 1.45^n 同源；
     *    下面 1.12^n 的指数也必须用它，不能换成已购总张数。 */
    double phase_scale = MUTATION_PHASE_COST_BASE + MUTATION_PHASE_COST_SLOPE * (double)phase;
    double fixed = base_cost * phase_scale * late_mutation_multiplier(mutation_id, phase) *
                   (1.0 - discount) * growth * first_discount;

    /* v26：后期 DNA 门票不再按固定基价，改为“不低于 N 秒产率”，与 ATP 门票同口径。
     * 用归一化产率（除以环境与限时增益），避免增益开关时同一张票价格抖动。
     * 原公式保留为 fixed：阶段 1–8 与低于下限的票仍按原价结算。 */
    if (phase >= DNA_TICKET_MIN_PHASE && valid_slot(game, species_slot)) {
        const SpeciesState *sp = &game->run.active_species[species_slot];
        SpeciesRates r = evolution_calculate_species_rates(game, species_slot);
        double env = r.environment_multiplier > 1e-9 ? r.environment_multiplier : 1.0;
        double buff = buffs_production_multiplier(game);
        double dna_rate = r.dna_per_second / (env * (buff > 1e-9 ? buff : 1.0));
        if (dna_rate > 1e-9) {
            double floor_price = DNA_TICKET_SECONDS * dna_rate *
                                 pow(DNA_TICKET_GROWTH, (double)required_mutation_count(sp));
            if (floor_price > fixed) {
                fixed = floor_price;
            }
        }
    }
    return ceil(fixed);
}

double evolution_mutation_cost(const GameState *game, int mutation_id)
{
    return evolution_mutation_cost_for_slot(game, 0, mutation_id);
}

int evolution_mutation_choice_count(const GameState *game)
{
    int level = game->legacy.levels[LEGACY_MUTATION];
    if (level >= 6) {
        return MUTATION_CHOICES_LV6;
    }
    return level >= 3 ? MUTATION_CHOICES_BONUS : MUTATION_CHOICES_BASE;
}

static int mutation_weight(const GameState *game, const MutationDef *def)
{
    if (def->rarity == 1) {
        return legacy_rare_mutation_weight(&game->legacy);
    }
    if (def->rarity == 2) {
        return MUTATION_WEIGHT_RARE;
    }
    return MUTATION_WEIGHT_COMMON;
}

/* 02 §6.4 第 3 条：Biomass 达到下一可用物种分化成本 60% 时保底一个关键突变 */
static int find_key_mutation(const GameState *game, const SpeciesState *species,
                             const int *pool, int pool_n)
{
    /* 第十二轮（D2）：只要下一阶段还缺必需突变，就强制占一个候选位。
     * v9 P0-18：主线后继改为显式表（species_main_child），不再用“最小 ID 子物种”；
     * 并把保底深度封在 MAINLINE_GUARANTEE_MAX_PHASE，避免最深一层变成必得。 */
    (void)game;
    int main_child = species_main_child(species->species_id);
    /* v14：额外分支物种不在主链表里，main_child 恒为 -1，于是支线候选永远没有
     * 保底位——候选 4 张全靠随机，实测阶段 1 的分支整局凑不齐前置，
     * 单局物种数卡在 13（硬门槛 3 要求 16–20）。这里给“非主线”也补一条保底：
     * 取该物种在分化规则表里的子节点，与主线同一套判定。 */
    if (main_child < 0) {
        int children[8];
        int child_count = species_children(species->species_id, children, 8);
        if (child_count > 0) {
            main_child = children[0];
        }
    }
    if (main_child < 0 || species_phase(main_child) > MAINLINE_GUARANTEE_MAX_PHASE) {
        return -1;
    }
    int required[4];
    int required_count = species_required_mutations(main_child, required, 4);
    int missing = 0;
    for (int r = 0; r < required_count; ++r) {
        if (!species_owns(species, required[r])) {
            ++missing;
        }
    }
    if (required_count > 0 && missing == 0) {
        return -1;
    }
    for (int r = 0; r < required_count; ++r) {
        if (species_owns(species, required[r])) {
            continue;
        }
        for (int p = 0; p < pool_n; ++p) {
            if (pool[p] == required[r]) {
                return required[r];
            }
        }
    }
    return -1;
}

const char *evolution_offer_block_reason(const GameState *game, int species_slot)
{
    if (game->phase != PHASE_RUNNING) {
        return "Evolution is paused.";
    }
    if (!valid_slot(game, species_slot)) {
        return "No such species slot.";
    }
    if (game->run.mutation_offer.active) {
        if (game->run.mutation_offer.species_slot == species_slot) {
            return 0;
        }
        return "Another species already has a pending mutation offer.";
    }
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (evolution_mutation_available(game, species_slot, id)) {
            return 0;
        }
    }
    return "No mutation is available for this species yet.";
}

MutationOfferState evolution_generate_mutation_offer_rng(const GameState *game, int species_slot,
                                                         unsigned int *rng_state)
{
    MutationOfferState offer;
    memset(&offer, 0, sizeof(offer));
    offer.species_slot = species_slot;

    if (!valid_slot(game, species_slot)) {
        return offer;
    }
    if (game->run.mutation_offer.active && game->run.mutation_offer.species_slot == species_slot) {
        return game->run.mutation_offer;
    }

    const SpeciesState *species = &game->run.active_species[species_slot];
    int pool[MUTATION_COUNT];
    int pool_n = 0;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (evolution_mutation_available(game, species_slot, id)) {
            pool[pool_n++] = id;
        }
    }
    if (pool_n == 0) {
        return offer;
    }

    int wanted = evolution_mutation_choice_count(game);
    if (wanted > pool_n) {
        wanted = pool_n;
    }

    bool used[MUTATION_COUNT];
    memset(used, 0, sizeof(used));
    int chosen[MAX_MUTATION_CHOICES];
    int chosen_n = 0;

    int forced = find_key_mutation(game, species, pool, pool_n);
    if (forced >= 0) {
        chosen[chosen_n++] = forced;
        used[forced] = true;
    }

    while (chosen_n < wanted) {
        int total = 0;
        for (int i = 0; i < pool_n; ++i) {
            if (!used[pool[i]]) {
                total += mutation_weight(game, mutation_get(pool[i]));
            }
        }
        if (total <= 0) {
            break;
        }
        unsigned int roll = tof_rng_next(rng_state) % (unsigned int)total;
        int accumulated = 0;
        int picked = -1;
        for (int i = 0; i < pool_n; ++i) {
            int id = pool[i];
            if (used[id]) {
                continue;
            }
            accumulated += mutation_weight(game, mutation_get(id));
            if ((int)roll < accumulated) {
                picked = id;
                break;
            }
        }
        if (picked < 0) {
            break;
        }
        chosen[chosen_n++] = picked;
        used[picked] = true;
    }

    if (chosen_n == 0) {
        return offer;
    }

    /* 第十二轮（D1）：保证候选里至少有一张“当下买得起”的牌（含 15 秒 DNA 收入）。
     * 若全都买不起，用池中最便宜的未选项替换当前最贵的非保底项。 */
    double dna_rate = evolution_calculate_species_rates(game, species_slot).dna_per_second;
    double budget = game->run.dna + 15.0 * dna_rate;
    bool affordable = false;
    for (int i = 0; i < chosen_n; ++i) {
        if (evolution_mutation_cost_for_slot(game, species_slot, chosen[i]) <= budget &&
            game->run.atp >= evolution_mutation_atp_cost(game, chosen[i])) {
            affordable = true;
            break;
        }
    }
    if (!affordable && chosen_n > 0) {
        int cheapest = -1;
        double cheapest_cost = 0.0;
        /* v19 D9：缓存了成本链与门票掩码后，全量扫描不再是瓶颈（v16 的 48 条截断已取消） */
        for (int i = 0; i < pool_n; ++i) {
            if (used[pool[i]]) {
                continue;
            }
            double cost = evolution_mutation_cost_for_slot(game, species_slot, pool[i]);
            if (cheapest < 0 || cost < cheapest_cost) {
                cheapest = pool[i];
                cheapest_cost = cost;
            }
        }
        int replace = -1;
        double highest_cost = -1.0;
        for (int i = 0; i < chosen_n; ++i) {
            if (forced >= 0 && chosen[i] == forced) {
                continue;
            }
            double cost = evolution_mutation_cost_for_slot(game, species_slot, chosen[i]);
            if (cost > highest_cost) {
                highest_cost = cost;
                replace = i;
            }
        }
        if (cheapest >= 0 && replace >= 0) {
            chosen[replace] = cheapest;
        }
    }

    offer.active = true;
    offer.choice_count = chosen_n;
    for (int i = 0; i < chosen_n; ++i) {
        double cost = evolution_mutation_cost_for_slot(game, species_slot, chosen[i]);
        /* 第十轮：被保底的关键突变打 40% 折扣，保证“知道缺什么就买得起” */
        if (forced >= 0 && chosen[i] == forced) {
            cost = ceil(cost * (1.0 - KEY_MUTATION_DISCOUNT));
        }
        offer.mutation_ids[i] = chosen[i];
        offer.dna_costs[i] = cost;
    }
    return offer;
}

MutationOfferState evolution_generate_mutation_offer(const GameState *game, int species_slot)
{
    unsigned int rng = game->run.rng_state;
    return evolution_generate_mutation_offer_rng(game, species_slot, &rng);
}

ActionCode evolution_open_mutation_offer(GameState *game, int species_slot)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (!valid_slot(game, species_slot)) {
        return ACTION_INVALID_TARGET;
    }
    if (game->run.mutation_offer.active) {
        if (game->run.mutation_offer.species_slot == species_slot) {
            return ACTION_OK;
        }
        /* 02 §6.4 第 7 条：候选只能被选择、分化或新轮清除，不能跨槽刷新 */
        return ACTION_REQUIREMENT_NOT_MET;
    }
    unsigned int rng = game->run.rng_state;
    MutationOfferState offer = evolution_generate_mutation_offer_rng(game, species_slot, &rng);
    if (!offer.active) {
        return ACTION_REQUIREMENT_NOT_MET;
    }
    game->run.rng_state = rng;
    game->run.mutation_offer = offer;
    game->run.mutation_refresh_count = 0;
    return ACTION_OK;
}

/* v14 E3 补充：放弃当前候选（不计购买、不退 DNA）。
 * 三个槽位共用一个候选位，若某个槽位的候选里没有任何能推进分化的卡，
 * 又不允许跨槽释放，额外分支就永远拿不到自己的前置（实测单局物种卡在 13）。
 * 放弃后由调用方负责冷却，避免靠“反复放弃 + 重开”白嫖候选。 */
void evolution_dismiss_mutation_offer(GameState *game)
{
    if (!game || !game->run.mutation_offer.active) {
        return;
    }
    memset(&game->run.mutation_offer, 0, sizeof(game->run.mutation_offer));
}

double evolution_mutation_refresh_cost(const GameState *game)
{
    const MutationOfferState *offer = &game->run.mutation_offer;
    if (!offer->active || offer->choice_count <= 0) {
        return 0.0;
    }
    double cheapest = offer->dna_costs[0];
    for (int i = 1; i < offer->choice_count; ++i) {
        if (offer->dna_costs[i] < cheapest) cheapest = offer->dna_costs[i];
    }
    double anchor = cheapest * MUTATION_REFRESH_CHEAP_SHARE;
    if (anchor < MUTATION_REFRESH_MIN) anchor = MUTATION_REFRESH_MIN;
    double share = game->run.dna * MUTATION_REFRESH_DNA_SHARE;
    double cost = share < anchor ? share : anchor;
    cost *= pow(MUTATION_REFRESH_GROWTH, (double)game->run.mutation_refresh_count);
    /* 余额为 0 时 min() 会让刷新免费，留 1 DNA 的硬地板。 */
    if (cost < 1.0) cost = 1.0;
    return ceil(cost);
}

ActionCode evolution_refresh_mutation_offer(GameState *game, int species_slot)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (!valid_slot(game, species_slot)) {
        return ACTION_INVALID_TARGET;
    }
    MutationOfferState *offer = &game->run.mutation_offer;
    if (!offer->active || offer->species_slot != species_slot) {
        return ACTION_INVALID_TARGET;
    }
    if (game->run.mutation_refresh_count >= MUTATION_REFRESH_LIMIT) {
        return ACTION_LEVEL_MAXED;
    }
    double cost = evolution_mutation_refresh_cost(game);
    if (!isfinite(cost) || cost < 0.0) {
        return ACTION_INVALID_TARGET;
    }
    if (game->run.dna < cost) {
        return ACTION_NOT_ENOUGH_DNA;
    }
    unsigned int rng = game->run.rng_state;
    /* v25 修复：evolution_generate_mutation_offer_rng 有一条缓存——
     * 「已有候选且同槽位」时直接原样返回。刷新正好命中这条缓存，
     * 于是 DNA 被扣、次数 +1，候选却一模一样（实测三次刷新均为 1、64）。
     * 这里先把 active 置假绕过缓存，失败时再还原，保证「换一批」真的换。 */
    MutationOfferState saved = game->run.mutation_offer;
    game->run.mutation_offer.active = false;
    MutationOfferState fresh = evolution_generate_mutation_offer_rng(game, species_slot, &rng);
    if (!fresh.active) {
        game->run.mutation_offer = saved;
        return ACTION_REQUIREMENT_NOT_MET;
    }
    game->run.dna -= cost;
    game->run.rng_state = rng;
    game->run.mutation_offer = fresh;
    ++game->run.mutation_refresh_count;
    return ACTION_OK;
}

ActionCode evolution_apply_mutation(GameState *game, int species_slot, int mutation_id)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (!valid_slot(game, species_slot)) {
        return ACTION_INVALID_TARGET;
    }
    MutationOfferState *offer = &game->run.mutation_offer;
    if (!offer->active || offer->species_slot != species_slot) {
        return ACTION_INVALID_TARGET;
    }
    int choice = -1;
    for (int i = 0; i < offer->choice_count; ++i) {
        if (offer->mutation_ids[i] == mutation_id) {
            choice = i;
            break;
        }
    }
    if (choice < 0) {
        return ACTION_INVALID_TARGET;
    }

    SpeciesState *species = &game->run.active_species[species_slot];
    if (species_owns(species, mutation_id)) {
        return ACTION_INVALID_TARGET;
    }
    double cost = offer->dna_costs[choice];
    if (game->run.dna < cost) {
        return ACTION_NOT_ENOUGH_DNA;
    }
    /* 第十五轮：阶段 8 起的高阶突变额外收 ATP */
    double atp_cost = evolution_mutation_atp_cost(game, mutation_id);
    if (game->run.atp < atp_cost) {
        return ACTION_NOT_ENOUGH_ATP;
    }

    game->run.dna -= cost;
    game->run.atp -= atp_cost;
    species->mutations[mutation_id] = true;
    game->run.discovered_mutations[mutation_id] = true;
    game->legacy.codex_mutations[mutation_id] = true;
    memset(&game->run.mutation_offer, 0, sizeof(game->run.mutation_offer));
    return ACTION_OK;
}

/* ---------------- 物种分化 ---------------- */

ActionCode evolution_validate_speciation(const GameState *game, int species_slot,
                                         int target_species_id)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (!valid_slot(game, species_slot) || target_species_id < 0 ||
        target_species_id >= SPECIES_COUNT) {
        return ACTION_INVALID_TARGET;
    }
    const SpeciesState *parent = &game->run.active_species[species_slot];
    bool parent_edge = species_has_parent(target_species_id, parent->species_id);
    /* v10 P1-11：阶段 6 起主谱系分化给“2 选 1”——主链节点或同阶段支线物种
     * （支线直接从规则表挑，不改生态位数值；突变前置与门票照常检查）。 */
    if (!parent_edge && parent->is_main_lineage &&
        species_phase(parent->species_id) >= BRANCH_SPECIATION_MIN_PHASE) {
        int branches[SPECIES_COUNT];
        int branch_count = species_branch_candidates(parent->species_id, branches, SPECIES_COUNT);
        for (int i = 0; i < branch_count; ++i) {
            if (branches[i] == target_species_id) {
                parent_edge = true;
                break;
            }
        }
    }
    if (target_species_id == parent->species_id || !parent_edge) {
        return ACTION_INVALID_TARGET;
    }
    /* v8 P0-17：本纪元阶段封顶后只能横向扩展，不能跨阶段 */
    if (species_phase(target_species_id) > evolution_era_stage_cap(game)) {
        return ACTION_REQUIREMENT_NOT_MET;
    }

    /* v14 共享基因组：额外分支与主谱系同源，不额外消耗前置突变——
     * 支线只付生物量门票（×1.25）与纪元阶段上限，不再为每个支线物种重复买卡。
     * 若不这样，每多一个支线物种就多 1–2 张突变，“张数”与“物种数”永远对冲。 */
    if (!parent->is_main_lineage && species_branch_depth(target_species_id) > BRANCH_MAX_DEPTH) {
        return ACTION_REQUIREMENT_NOT_MET;
    }
    if (parent->is_main_lineage) {
        int required[4];
        int required_count = species_required_mutations(target_species_id, required, 4);
        for (int i = 0; i < required_count; ++i) {
            if (!evolution_slot_owns_mutation(game, species_slot, required[i])) {
                return ACTION_REQUIREMENT_NOT_MET;
            }
        }
    }
    int branch = -1;
    int level = 0;
    if (species_requires_legacy(target_species_id, &branch, &level)) {
        if (branch < 0 || branch >= 4 || game->legacy.levels[branch] < level) {
            return ACTION_REQUIREMENT_NOT_MET;
        }
    }
    if (game->run.biomass < evolution_speciation_cost(game, target_species_id)) {
        return ACTION_NOT_ENOUGH_BIOMASS;
    }
    return ACTION_OK;
}

ActionCode evolution_apply_speciation(GameState *game, int species_slot, int target_species_id,
                                      int option)
{
    ActionCode code = evolution_validate_speciation(game, species_slot, target_species_id);
    if (code != ACTION_OK) {
        return code;
    }
    int slots = evolution_max_speciation_slots(game);
    if (slots > MAX_ACTIVE_SPECIES) {
        slots = MAX_ACTIVE_SPECIES;
    }
    bool keep_parent = option == 1;

    RunState *run = &game->run;
    SpeciesState parent = run->active_species[species_slot];
    bool source_is_main = parent.is_main_lineage;
    /* 01 §5：option=1 保留亲本只允许从主谱系发起 */
    if (option == 1 && !source_is_main) {
        return ACTION_INVALID_TARGET;
    }

    /* 保留亲本：优先占用空槽，槽满时替换一个非主谱系的额外分支 */
    int keep_index = -1;
    if (keep_parent) {
        for (int i = 0; i < slots; ++i) {
            if (i == species_slot) {
                continue;
            }
            if (i >= run->active_species_count) {
                keep_index = i;
                break;
            }
        }
        if (keep_index < 0) {
            for (int i = slots - 1; i >= 0; --i) {
                if (i != species_slot && !run->active_species[i].is_main_lineage) {
                    keep_index = i;
                    break;
                }
            }
        }
        if (keep_index < 0) {
            return ACTION_REQUIREMENT_NOT_MET;
        }
    }
    double cost = evolution_speciation_cost(game, target_species_id);
    double parent_population = parent.population;

    SpeciesState child;
    memset(&child, 0, sizeof(child));
    child.species_id = target_species_id;
    child.is_main_lineage = source_is_main;
    memcpy(child.mutations, parent.mutations, sizeof(child.mutations));

    if (keep_parent) {
        child.population = fmax(MIN_ACTIVE_POPULATION,
                                parent_population * SPECIATION_CHILD_SHARE_KEEP);
        SpeciesState kept = parent;
        kept.is_main_lineage = false;
        kept.population = fmax(MIN_ACTIVE_POPULATION,
                               parent_population * SPECIATION_PARENT_SHARE_KEEP);
        run->active_species[species_slot] = child;
        run->active_species[keep_index] = kept;
        if (run->active_species_count <= keep_index) {
            run->active_species_count = keep_index + 1;
        }
    } else {
        child.population = fmax(SPECIATION_MIN_CHILD_POPULATION,
                                parent_population * SPECIATION_CHILD_SHARE_SOLO);
        /* 原地替换来源槽：主谱系或额外分支各自推进，互不吞并 */
        run->active_species[species_slot] = child;
        if (run->active_species_count <= species_slot) {
            run->active_species_count = species_slot + 1;
        }
    }

    run->biomass -= cost;
    run->discovered_species[target_species_id] = true;
    game->legacy.codex_species[target_species_id] = true;
    memset(&run->mutation_offer, 0, sizeof(run->mutation_offer));
    run->mutation_refresh_count = 0;
    return ACTION_OK;
}

/* ---------------- 容量扩张与应急储备 ---------------- */

/* v10 P0-22：时间本位定价锚。取主谱系产率并剔除两类瞬时乘数：
 *  - 环境倍率（危机期间 ×0.4–1.25，事件结束就恢复）；
 *  - 限时增益倍率（buff ×1.2/×1.5，15–30 s）。
 * 两者都是瞬态状态，不应让价格跟着抖；种群 / 突变 / 永久 / 洞见等持久乘数保留。
 * 全部计价函数（升级 / 容量 / 储备 / 分化与突变门票 / 子升级 / 点击）共用。 */
void evolution_price_rates(const GameState *game, double *atp_rate, double *biomass_rate,
                           double *knowledge_rate)
{
    double atp = 0.0, biomass = 0.0, knowledge = 0.0;
    int slot = evolution_main_slot(game);
    if (slot >= 0) {
        SpeciesRates rates = evolution_calculate_species_rates(game, slot);
        double env = rates.environment_multiplier > 1e-9 ? rates.environment_multiplier : 1.0;
        double buff = buffs_production_multiplier(game);
        double normalize = env * (buff > 1e-9 ? buff : 1.0);
        atp = rates.atp_per_second / normalize;
        biomass = rates.biomass_per_second / normalize;
        knowledge = rates.knowledge_per_second / normalize;
        if (!isfinite(atp) || atp < 0.0) atp = 0.0;
        if (!isfinite(biomass) || biomass < 0.0) biomass = 0.0;
        if (!isfinite(knowledge) || knowledge < 0.0) knowledge = 0.0;
    }
    if (atp_rate) *atp_rate = atp;
    if (biomass_rate) *biomass_rate = biomass;
    if (knowledge_rate) *knowledge_rate = knowledge;
}

double evolution_capacity_cost(const GameState *game)
{
    /* 容量 = ATP 部分（80 s 产率 ×1.06^L）+ 生物量部分（10 s 产率），双币并行。 */
    return evolution_capacity_atp_cost(game) + evolution_capacity_biomass_cost(game);
}

double evolution_capacity_atp_cost(const GameState *game)
{
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    /* v19 D4：容量上限 26 级 + 等比涨价，让这条出口撑到纪元后段（目标 ≥0.90T）。 */
    double cost = atp_rate * CAPACITY_ATP_SECONDS *
                  pow(CAPACITY_PRICE_GROWTH, (double)game->run.capacity_levels);
    if (cost < CAPACITY_COST_FLOOR) {
        cost = CAPACITY_COST_FLOOR;
    }
    return ceil(cost);
}

double evolution_capacity_biomass_cost(const GameState *game)
{
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    double cost = biomass_rate * CAPACITY_BIOMASS_SECONDS;
    if (cost < CAPACITY_BIOMASS_FLOOR) {
        cost = CAPACITY_BIOMASS_FLOOR;
    }
    return ceil(cost);
}

ActionCode evolution_apply_capacity_upgrade(GameState *game)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    /* 第十轮：CAPACITY_MAX_LEVEL < 0 表示无上限，Biomass 始终有出口 */
    if (CAPACITY_MAX_LEVEL >= 0 && game->run.capacity_levels >= CAPACITY_MAX_LEVEL) {
        return ACTION_LEVEL_MAXED;
    }
    double atp_cost = evolution_capacity_atp_cost(game);
    double biomass_cost = evolution_capacity_biomass_cost(game);
    if (game->run.biomass < biomass_cost) {
        return ACTION_NOT_ENOUGH_BIOMASS;
    }
    if (game->run.atp < atp_cost) {
        return ACTION_NOT_ENOUGH_ATP;
    }
    game->run.biomass -= biomass_cost;
    game->run.atp -= atp_cost;
    ++game->run.capacity_levels;
    return ACTION_OK;
}

double evolution_reserve_cost(const GameState *game)
{
    /* 储备时间本位：每级 45 s 产率 ×1.09^L，RESERVE_COST_ATP 是地板；
     * 减伤 0.90^n 在第 16 级触底。 */
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    /* v19 D3：储备加等比涨价——不涨价的出口会在纪元中段就买满（实测 210 s ≈ 0.35T），
     * 后半段 ATP 无处可花。减伤曲线 0.90^n 与 16 级上限一律不动。 */
    double cost = atp_rate * RESERVE_ATP_SECONDS *
                  pow(RESERVE_PRICE_GROWTH, (double)game->run.reserve_levels);
    if (cost < RESERVE_COST_ATP) {
        cost = RESERVE_COST_ATP;
    }
    return ceil(cost);
}

ActionCode evolution_apply_reserve(GameState *game)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (RESERVE_MAX_LEVEL >= 0 && game->run.reserve_levels >= RESERVE_MAX_LEVEL) {
        return ACTION_LEVEL_MAXED;
    }
    double cost = evolution_reserve_cost(game);
    if (game->run.atp < cost) {
        return ACTION_NOT_ENOUGH_ATP;
    }
    game->run.atp -= cost;
    ++game->run.reserve_levels;
    return ACTION_OK;
}

/* ---------------- 第九轮：理念与子升级 ---------------- */

int evolution_sub_upgrade_level(const GameState *game, int species_slot)
{
    const SpeciesState *species = slot_species(game, species_slot);
    return species ? game->run.tech_levels[species->species_id] : 0;
}

const SubUpgradeDef *evolution_sub_upgrade_next(const GameState *game, int species_slot)
{
    const SpeciesState *species = slot_species(game, species_slot);
    if (!species) {
        return 0;
    }
    int level = game->run.tech_levels[species->species_id];
    for (int i = 0; i < evolution_sub_upgrade_count(); ++i) {
        const SubUpgradeDef *def = evolution_sub_upgrade_get(i);
        if (def->species_id == species->species_id && def->tier == level) {
            return def;
        }
    }
    return 0;
}

double evolution_sub_upgrade_multiplier(const GameState *game, int species_slot)
{
    const SpeciesState *species = slot_species(game, species_slot);
    if (!species) {
        return 1.0;
    }
    int level = game->run.tech_levels[species->species_id];
    double multiplier = 1.0;
    for (int i = 0; i < evolution_sub_upgrade_count(); ++i) {
        const SubUpgradeDef *def = evolution_sub_upgrade_get(i);
        if (def->species_id == species->species_id && def->tier < level) {
            multiplier *= def->multiplier;
        }
    }
    return multiplier;
}

double evolution_sub_upgrade_cost(const GameState *game, const SubUpgradeDef *def)
{
    if (!def) {
        return 0.0;
    }
    /* 子升级时间本位：42 s 主谱系知识产率，base_knowledge_cost 是地板。
     * 子升级乘算知识收入本身，形成自限反馈：买一层 → 收入 ×1.35 → 下一层贵 35%。 */
    double atp_rate = 0.0, biomass_rate = 0.0, knowledge_rate = 0.0;
    evolution_price_rates(game, &atp_rate, &biomass_rate, &knowledge_rate);
    double cost = knowledge_rate * SUB_UPGRADE_KNOWLEDGE_SECONDS;
    /* v10：地板随阶段压缩，否则压缩后中高阶段的子升级永远买不起 */
    double floor_cost = def->base_knowledge_cost *
                        pow(PHASE_RATE_COMPRESSION, (double)species_phase(def->species_id));
    if (cost < floor_cost) {
        cost = floor_cost;
    }
    return ceil(cost);
}

ActionCode evolution_apply_sub_upgrade(GameState *game, int species_slot)
{
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    if (!valid_slot(game, species_slot)) {
        return ACTION_INVALID_TARGET;
    }
    const SubUpgradeDef *next = evolution_sub_upgrade_next(game, species_slot);
    if (!next) {
        /* 区分“该物种没有子升级”与“已满层” */
        int species_id = game->run.active_species[species_slot].species_id;
        for (int i = 0; i < evolution_sub_upgrade_count(); ++i) {
            if (evolution_sub_upgrade_get(i)->species_id == species_id) {
                return ACTION_LEVEL_MAXED;
            }
        }
        return ACTION_INVALID_TARGET;
    }
    double cost = evolution_sub_upgrade_cost(game, next);
    if (game->run.knowledge < cost) {
        return ACTION_NOT_ENOUGH_KNOWLEDGE;
    }
    game->run.knowledge -= cost;
    ++game->run.tech_levels[next->species_id];
    return ACTION_OK;
}

double evolution_knowledge_per_second(const GameState *game)
{
    double total = 0.0;
    for (int i = 0; i < game->run.active_species_count && i < MAX_ACTIVE_SPECIES; ++i) {
        total += evolution_calculate_species_rates(game, i).knowledge_per_second;
    }
    return total;
}

/* 第十六轮：洞见——无上限知识升级，价格指数增长，每级 +2% 全产率 */
double evolution_insight_cost(const GameState *game)
{
    /* v10：洞见地板按“首个产出理念的阶段（6）”压缩，否则压缩后永远买不起 */
    double base = INSIGHT_BASE_COST * pow(PHASE_RATE_COMPRESSION, 6.0);
    return base * pow(INSIGHT_COST_GROWTH, (double)game->run.insight_levels);
}

int evolution_insight_level(const GameState *game)
{
    return game->run.insight_levels;
}

double evolution_insight_multiplier(const GameState *game)
{
    return pow(1.0 + INSIGHT_BONUS_PER_LEVEL, (double)game->run.insight_levels);
}

ActionCode evolution_apply_insight(GameState *game)
{
    if (!game) return ACTION_INVALID_TARGET;
    if (game->phase != PHASE_RUNNING) {
        return ACTION_INVALID_PHASE;
    }
    double cost = evolution_insight_cost(game);
    if (game->run.insight_levels < 0 || game->run.insight_levels == INT_MAX
        || !isfinite(cost) || !isfinite(evolution_insight_multiplier(game) * (1.0 + INSIGHT_BONUS_PER_LEVEL))) {
        return ACTION_LEVEL_MAXED;
    }
    if (!isfinite(game->run.knowledge)) return ACTION_REQUIREMENT_NOT_MET;
    if (game->run.knowledge < cost) {
        return ACTION_NOT_ENOUGH_KNOWLEDGE;
    }
    game->run.knowledge -= cost;
    ++game->run.insight_levels;
    return ACTION_OK;
}

/* ---------------- 特征与产率 ---------------- */

int evolution_slot_trait_total(const GameState *game, int species_slot, EnvironmentTrait trait)
{
    const SpeciesState *species = slot_species(game, species_slot);
    if (!species || trait < 0 || trait >= TRAIT_COUNT) {
        return 0;
    }
    int total = species_base_trait(species->species_id, trait);
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (!species->mutations[id]) {
            continue;
        }
        const MutationDef *def = mutation_get(id);
        if (def) {
            total += def->trait_bonus[trait];
        }
    }
    int synergy_traits[TRAIT_COUNT];
    evolution_synergy_bonuses(game, species_slot, 0, 0, 0, 0, 0, synergy_traits);
    total += synergy_traits[trait];
    return total;
}

static bool slot_has_synergy(const GameState *game, int species_slot)
{
    if (!legacy_synergy_enabled(&game->legacy) || game->run.active_species_count < 2) {
        return false;
    }
    if (species_slot < 0 || species_slot >= game->run.active_species_count) {
        return false;
    }
    EcologyTag a = species_ecology(game->run.active_species[species_slot].species_id);
    /* 三槽：只要存在任一异标签伙伴即视为协同，不叠加 */
    for (int i = 0; i < game->run.active_species_count; ++i) {
        if (i == species_slot) {
            continue;
        }
        if (species_ecology(game->run.active_species[i].species_id) != a) {
            return true;
        }
    }
    return false;
}

/* 生态韧性：本纪每存活一种危机，全局产率 +5%，最多 +15% */
static double resilience_multiplier(const GameState *game)
{
    int survived = 0;
    for (int id = 1; id < ENV_COUNT && id < MAX_ENVIRONMENTS; ++id) {
        if (game->run.survived_crises[id]) {
            ++survived;
        }
    }
    double bonus = survived * RESILIENCE_PER_CRISIS;
    if (bonus > RESILIENCE_CAP) {
        bonus = RESILIENCE_CAP;
    }
    return 1.0 + bonus;
}

SpeciesRates evolution_calculate_species_rates(const GameState *game, int species_slot)
{
    SpeciesRates rates;
    memset(&rates, 0, sizeof(rates));
    rates.environment_multiplier = 1.0;

    const SpeciesState *species = slot_species(game, species_slot);
    const SpeciesDef *def = species ? species_get(species->species_id) : 0;
    if (!species || !def) {
        return rates;
    }

    double mutation_atp = 0.0;
    double mutation_biomass = 0.0;
    double mutation_dna = 0.0;
    double mutation_cap = 0.0;
    double mutation_growth = 0.0;
    double mutation_knowledge = 0.0;
    for (int id = 0; id < MUTATION_COUNT; ++id) {
        if (!species->mutations[id]) {
            continue;
        }
        const MutationDef *mutation = mutation_get(id);
        if (!mutation) {
            continue;
        }
        double bonus_scale = id >= ROUND15_MUTATION_FIRST_ID ? ROUND15_MUTATION_BONUS_SCALE : 1.0;
        mutation_atp += mutation->atp_bonus * bonus_scale;
        mutation_biomass += mutation->biomass_bonus * bonus_scale;
        mutation_dna += mutation->dna_bonus * bonus_scale;
        mutation_cap += mutation->cap_bonus * bonus_scale;
        mutation_growth += mutation->growth_bonus * bonus_scale;
        mutation_knowledge += evolution_mutation_knowledge_bonus(id);
    }

    const RunState *run = &game->run;
    /* v10 P0-23：单轮升级收益收一次平方根——等级数字回到 18–26，倍率可读 */
    double run_metabolism = 1.0 + RUN_METABOLISM_BONUS_PER_LEVEL *
                            sqrt((double)run->run_upgrade_levels[UPGRADE_METABOLISM]);
    double run_reproduction = 1.0 + RUN_REPRODUCTION_BONUS_PER_LEVEL *
                              sqrt((double)run->run_upgrade_levels[UPGRADE_REPRODUCTION]);
    double run_genome = 1.0 + RUN_GENOME_BONUS_PER_LEVEL *
                        sqrt((double)run->run_upgrade_levels[UPGRADE_GENOME]);

    double permanent_atp = legacy_atp_multiplier(&game->legacy);
    double permanent_biomass = legacy_biomass_multiplier(&game->legacy);
    double permanent_dna = legacy_dna_multiplier(&game->legacy);

    double diversity = slot_has_synergy(game, species_slot) ? legacy_synergy_multiplier(&game->legacy)
                                                           : 1.0;
    double production = legacy_production_multiplier(&game->legacy);
    /* 第十六轮：洞见（每级 +2%）与限时增益共同放大四类资源产率 */
    double insight_buff = evolution_insight_multiplier(game) * buffs_production_multiplier(game);
    double environment = environment_multiplier_for_slot(game, species_slot);
    double population_scale = species->population / 10.0;
    double dna_scale = pow(population_scale, DNA_POPULATION_EXPONENT);

    /* 可玩性扩展：突变共振 + 物种基石 + 生态韧性 */
    double syn_atp = 1.0;
    double syn_biomass = 1.0;
    double syn_dna = 1.0;
    double syn_cap = 1.0;
    double syn_growth = 1.0;
    evolution_synergy_bonuses(game, species_slot, &syn_atp, &syn_biomass, &syn_dna, &syn_cap,
                              &syn_growth, 0);

    const SpeciesKeystone *keystone = species_keystone(species->species_id);
    /* v14 E10：支线基石加成减半，避免新加的方向卡物种比主线更划算。 */
    double key_scale = (species->species_id >= SPECIES_V14_P1_0
                        && !species_is_mainline(species->species_id)) ? 0.5 : 1.0;
    double key_atp = keystone ? 1.0 + keystone->atp_bonus * key_scale : 1.0;
    double key_biomass = keystone ? 1.0 + keystone->biomass_bonus * key_scale : 1.0;
    double key_dna = keystone ? 1.0 + keystone->dna_bonus * key_scale : 1.0;
    double key_cap = keystone ? 1.0 + keystone->cap_bonus * key_scale : 1.0;
    double key_growth = keystone ? 1.0 + keystone->growth_bonus * key_scale : 1.0;
    double key_event = 1.0;
    if (keystone && run->current_environment_id == ENV_LOW_LIGHT_PERIOD) {
        key_event *= 1.0 + keystone->low_light_bonus;
    }
    if (keystone && run->current_environment_id == ENV_TOXIC_BLOOM) {
        key_event *= 1.0 + keystone->toxin_bonus;
    }
    double resilience = resilience_multiplier(game);
    double eco_atp = syn_atp * key_atp * key_event * resilience;
    double eco_biomass = syn_biomass * key_biomass * key_event * resilience;
    double eco_dna = syn_dna * key_dna * key_event * resilience;

    rates.environment_multiplier = environment;
    rates.synergy_active = diversity > 1.0;
    /* v10：每阶段收入压缩。价格按产率计价，所以压缩不改变节奏，
     * 只把后期 ATP / 生物量 / 理念的绝对量级收进验收带宽。DNA 不压缩。 */
    double phase_compress = pow(PHASE_RATE_COMPRESSION, (double)species_phase(species->species_id));
    /* 第九轮：子升级乘算该物种全部产率；阶段 >= 6 的物种产出理念 */
    double sub = evolution_sub_upgrade_multiplier(game, species_slot);
    rates.atp_per_second = def->base_atp * population_scale * run_metabolism *
                           (1.0 + mutation_atp) * environment * permanent_atp * diversity *
                           production * eco_atp * sub * insight_buff * phase_compress;
    rates.biomass_per_second = def->base_biomass * population_scale * run_reproduction *
                               (1.0 + mutation_biomass) * environment * permanent_biomass *
                               diversity * production * eco_biomass * sub * insight_buff *
                               phase_compress;
    double knowledge_scale = pow(population_scale, KNOWLEDGE_POPULATION_EXPONENT);
    /* 阶段 0–1 的 DNA 产出 ×1.40（EARLY_DNA_BONUS），缓解开局饥饿 */
    double early_dna = species_phase(species->species_id) <= EARLY_DNA_MAX_PHASE ? EARLY_DNA_BONUS
                                                                               : 1.0;
    /* v10：DNA 起手斜坡。首突变验收要 35–60 s，但纪元 1 要跑到阶段 8 又需要
     * 足够的 DNA 总量；用 0→120 s 的斜坡同时满足两者（0.33× 起，120 s 后满额）。 */
    double dna_ramp = DNA_RAMP_START +
                      (1.0 - DNA_RAMP_START) * fmin(1.0, run->elapsed_time / DNA_RAMP_SECONDS);
    rates.dna_per_second = def->base_dna * dna_scale * DNA_INCOME_SCALE * dna_ramp * run_genome *
                           (1.0 + mutation_dna) * environment * permanent_dna * diversity *
                           production * eco_dna * sub * early_dna * insight_buff;
    rates.knowledge_per_second = def->base_knowledge * knowledge_scale * run_genome *
                                 (1.0 + mutation_knowledge) * environment * production *
                                 diversity * sub * insight_buff * phase_compress;

    double cap = def->base_cap * (1.0 + mutation_cap) * legacy_cap_multiplier(&game->legacy) *
                 syn_cap * key_cap;
    cap *= 1.0 + CAPACITY_GAIN_PER_LEVEL * run->capacity_levels;
    rates.final_population_cap = cap;

    double positive_growth = 0.0;
    if (species->population < cap && cap > 0.0) {
        positive_growth = species->population * def->base_growth * POP_GROWTH_SCALE *
                          run_reproduction *
                          (1.0 + mutation_growth) * syn_growth * key_growth *
                          (1.0 - species->population / cap);
    }

    double event_loss = 0.0;
    double damage = environment_damage_per_second(run->current_environment_id);
    if (damage > 0.0) {
        int stage = species_phase(species->species_id);
        double stage_scale = CRISIS_EARLY_SCALE + CRISIS_DAMAGE_STAGE_SCALE * (double)stage;
        double reserve_scale = reserve_damage_scale(run->reserve_levels);
        event_loss = species->population * damage * (2.0 - environment) * stage_scale;
        event_loss *= CRISIS_DAMAGE_MULTIPLIER;
        if (keystone) {
            event_loss *= (1.0 - keystone->crisis_damage_reduction);
        }
        event_loss *= (1.0 - legacy_crisis_damage_reduction(&game->legacy));
        event_loss *= reserve_scale;
        if (species->is_main_lineage && run->adaptation_shield_active) {
            event_loss *= (1.0 - legacy_shield_damage_reduction(&game->legacy));
        }
    }

    rates.population_delta_per_second = positive_growth - event_loss;
    /* v27 方案 2a：资源封锁只乘四类产出，不进入上面的伤害公式，
     * 否则 environment 变低会同时抬高 (2 - environment) 的伤害，形成双重惩罚。 */
    double production_scale = environment_production_scale(run->current_environment_id);
    if (production_scale != 1.0) {
        rates.atp_per_second *= production_scale;
        rates.biomass_per_second *= production_scale;
        rates.dna_per_second *= production_scale;
        rates.knowledge_per_second *= production_scale;
    }
    return rates;
}

