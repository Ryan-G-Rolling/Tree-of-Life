# -*- coding: utf-8 -*-
"""生成图鉴图片下的三句科普；同类条目共用主题，幻想内容明确标识。

只读规则表的名称与分类，不把游戏加成或解锁条件当作科学事实。
运行后需同步 tools/gen_glyphs.py。生成结果不改变规则、ID 或存档。
"""
import re
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPECIES_C = os.path.join(ROOT, "src", "species.c")
EVO_C = os.path.join(ROOT, "src", "evolution.c")
CODEX_C = os.path.join(ROOT, "src", "codex.c")

# 先匹配具体主题，避免“核”覆盖“核糖体”、“共生”覆盖“叶绿体”。
# 每条三句，解释概念、机制和一个容易忽略的事实。
TOPICS = [
    (("核糖体", "Ribosom"), "核糖体负责把遗传信息翻译成蛋白质。它沿着信使RNA读取密码，并把氨基酸连接起来。细菌和人体细胞都有核糖体，但它不是细胞核。"),
    (("叶绿体", "Chloroplast"), "叶绿体是植物和藻类进行光合作用的主要场所。它的祖先是被其他细胞接纳的蓝细菌。它至今仍保留自己的DNA，是内共生留下的证据。"),
    (("线粒体", "Mitochond"), "线粒体通过细胞呼吸，把养分中的部分能量转存到ATP中。它起源于古老的内共生细菌，仍保留少量自己的DNA。细胞呼吸不等于肺的呼吸，植物细胞也需要它。"),
    (("蓝细菌", "Cyanobacter"), "蓝细菌能利用阳光进行产氧光合作用。它们及其祖先释放的氧气，参与改变了地球早期的大气。蓝细菌没有细胞核，虽然俗称蓝藻，却属于细菌。"),
    (("硫", "热泉", "化能", "Sulfur", "Vent", "Chemosynth"), "一些微生物能利用硫化氢、氢气或二价铁等物质的氧化反应获取能量。化能自养生物还能用这些能量固定二氧化碳。深海热泉周围的一些食物网因此不直接依赖阳光。"),
    (("固氮", "氮感", "Nitrogen", "Nitroplast"), "空气中虽然含有大量氮气，多数生物却不能直接利用它。固氮微生物用固氮酶把氮气转成氨。豆科植物根瘤中的共生菌，能为植物提供一部分可利用的氮。"),
    (("菌根", "Mycorrh"), "菌根是真菌与植物根部形成的共生结构。真菌的菌丝帮助根系获取水分和矿物养分，植物则提供光合作用产生的碳。双方的收益会随土壤和环境条件变化。"),
    (("地衣", "Lichen"), "地衣通常由真菌与绿藻或蓝细菌共同构成。真菌提供结构与保水条件，光合伙伴提供有机物。有些地衣能在裸岩上生长，但生长速度很慢。"),
    (("珊瑚", "Coral"), "珊瑚虫是动物，许多造礁珊瑚与光合藻类共生。珊瑚虫分泌的碳酸钙骨骼，经过长期累积形成礁体。持续高温可能破坏这种共生关系，引发珊瑚白化。"),
    (("真菌", "菌丝", "分解", "Fung", "Saprotroph", "Decompos"), "真菌依靠吸收有机物获得营养，不能像植物那样进行光合作用。许多真菌先把消化酶释放到体外，再吸收分解产物。它们参与分解枯枝落叶，让养分重新进入生态循环。"),
    (("几丁质", "Chitin"), "几丁质是由糖类单元连接成的结构材料。节肢动物的外骨骼和许多真菌的细胞壁都含有它。外骨骼能提供保护，但也使节肢动物的生长需要经历蜕皮。"),
    (("海绵", "Sponge"), "海绵是结构较简单的多细胞动物，通常固定在水底生活。它们让水流经过体内孔道，从中滤取细小颗粒和微生物。海绵没有像人类那样的神经系统和消化道。"),
    (("鱼", "Fish"), "多数鱼类通过鳃从水中获取氧气，用鳍控制姿态和方向。鳃上丰富的薄壁结构有助于气体交换。水里能溶解的氧有限，因此水温和水流都会影响鱼的生存。"),
    (("蕨", "Fern"), "蕨类有输送水分和养分的维管组织，但不产生种子。它们靠孢子扩散，生活史中还有一个较小的配子体阶段。多数蕨类受精时仍需要水帮助精子移动。"),
    (("苔", "Moss"), "苔藓通常矮小，能直接从体表吸收水分。它们没有像树木那样发达的维管组织，因此容易受湿度影响。许多苔藓干燥时会降低活动，重新吸水后恢复生长。"),
    (("鞭毛", "Flagell"), "鞭毛能帮助细胞在液体中移动。细菌鞭毛常由旋转的分子马达驱动，真核细胞鞭毛则主要靠内部微管弯曲。外观相似的运动结构，背后可以有不同的工作原理。"),
    (("膜", "Lipid", "Vesicle", "Membrane"), "细胞膜主要由脂质双分子层和蛋白质组成。它把细胞内外分开，并有选择地控制物质进出。膜并不是密不透风的外壳，许多运输过程还需要消耗能量。"),
    (("发酵", "Ferment"), "发酵能帮助细胞在不依赖氧气的情况下持续分解糖。与有氧呼吸相比，这种方式从同样的糖中获得的ATP较少。酵母酿酒和乳酸菌制作酸奶，都利用了不同类型的发酵。"),
    (("光合", "藻", "Photosynth", "Alga"), "光合作用把光能转成化学能，并可用于把二氧化碳固定成有机物。植物、藻类和蓝细菌进行的产氧光合作用会释放氧气。不过，并不是所有类型的光合作用都会产氧。"),
    (("DNA", "修复", "校对", "Repair", "Proofread"), "DNA通过碱基排列储存遗传信息，复制时可能发生错误。细胞的校对和修复机制能纠正其中一部分错误。保留下来的变异不一定有益，它们的影响取决于具体位置和环境。"),
    (("RNA", "核酶", "Ribozyme"), "RNA既能传递遗传信息，有些RNA也能催化化学反应。能发挥催化作用的RNA被称为核酶。这种双重能力是科学家提出RNA世界假说的一项依据，但生命起源仍有许多未知。"),
    (("细胞核", "Nucleus"), "细胞核用核膜把大部分遗传物质与细胞质分隔开。真核细胞在核内转录RNA，再在细胞质中的核糖体上合成蛋白质。细菌没有细胞核，但同样拥有遗传物质。"),
    (("耐热", "耐寒", "极端", "Extremo", "Thermo", "Cryo"), "嗜极生物能适应高温、高盐或强酸等特定环境。它们的膜和蛋白质常有适合当地条件的结构。耐受一种极端条件，并不代表能同时耐受所有极端环境。"),
    (("密度感应", "Quorum"), "一些细菌会释放并感知信号分子。信号浓度随细胞密度变化，能够触发群体行为。这种密度感应可参与调节发光、生物膜形成或毒力。"),
    (("共生", "Symbio"), "共生指不同物种之间长期而密切的共同生活。它既可能让双方受益，也可能只让一方受益甚至伤害另一方。生物之间的关系还会随环境条件发生变化。"),
    (("多细胞", "组织", "群落", "分化", "Multicell", "Tissue", "Colony"), "多细胞生物的细胞可以承担不同工作。许多细胞拥有相同的基因组，却因基因表达不同而形成不同类型。细胞间的信号与黏合机制，让这些分工能够协调起来。"),
    (("神经", "脑", "认知", "感官", "Neural", "Cognit", "Brain"), "神经元通过电信号和化学信号传递信息。许多神经元组成的回路，能参与感觉、运动、学习和记忆。认知并不只由神经元数量决定，连接方式和活动模式同样重要。"),
    (("戴森", "Dyson"), "戴森结构是围绕恒星收集能量的假想工程。较常见的讨论是由许多独立装置组成的群体，而非一整块实心外壳。目前没有确认存在的戴森结构，游戏中的形态属于科幻推演。"),
    (("量子", "Quantum"), "量子计算利用量子态来处理信息。它可能加速某些特定问题，却不能让所有计算任务都变快。量子纠缠也不能用来实现超光速通信。"),
    (("轨道", "太空", "航天", "Orbital", "Space"), "轨道上的物体并非脱离了引力，而是在持续自由落体。足够的横向速度使它不断绕过地表。长期太空生活还需要处理辐射防护、空气和水的循环等问题。"),
    (("文明", "城市", "技术", "工业", "Civil", "City", "Industr", "Techn"), "文字和其他记录工具让知识可以跨代积累。城市中的分工需要稳定的食物、能源和物资运输。技术能改变资源利用方式，也会带来新的环境与协作问题。"),
    (("原始", "Protocell", "Proto Cell"), "原始细胞是研究生命起源时使用的一类模型。简单的膜结构可以包住分子，让内部反应与外界有所区别。这类模型帮助检验生命起源假说，并不是已经确认的最早生命样貌。"),
]
# 共享主题说明只描述相关机制，不断言游戏中的复合物种真实存在。
TOPICS += [
    (("细胞壁", "Cell Wall"), "细胞壁位于细胞膜外，帮助细胞维持形状并抵抗渗透压力。细菌、植物和真菌的细胞壁材料并不相同。动物细胞通常没有细胞壁。"),
    (("呼吸", "Respirat", "Proton Gradient"), "细胞呼吸把有机物中的部分能量转存到ATP中。电子传递链能建立跨膜的质子梯度，再由ATP合酶利用它合成ATP。不同生物采用的电子供体和受体并不完全相同。"),
    (("酶", "蛋白", "Enzyme", "Protein", "Catalysis"), "酶能降低化学反应所需的活化能，加快反应速度。多数酶是蛋白质，其形状会影响它能结合哪些分子。酶不会凭空产生能量，温度和酸碱度也会影响它的活性。"),
    (("纤毛", "伪足", "变形", "Ciliary", "Pseudopod", "Amoeboid"), "真核细胞的运动常依赖细胞骨架。微管可以参与纤毛摆动，肌动蛋白网络则能帮助细胞改变形状。细胞骨架还参与细胞分裂和内部物质运输。"),
    (("骨", "关节", "肌", "脊", "Skeleton", "Vertebra", "Jointed", "Collagen"), "骨骼和其他支撑结构为身体提供形状与保护。肌肉或其他运动结构施加的力，需要通过这些支撑传递。内骨骼与外骨骼各有优势，没有一种结构适合所有生活方式。"),
    (("鳃", "肺", "血红蛋白", "循环", "Gill", "Lung", "Hemoglobin", "Circulat"), "动物需要把氧气送到细胞，并排出代谢产生的二氧化碳。鳃或肺扩大了与环境进行气体交换的面积，循环系统再把气体运往全身。不同动物使用的呼吸器官和载氧分子可以很不一样。"),
    (("种子", "维管", "木质", "气孔", "Seed", "Vascular", "Stomat"), "植物通过木质部运输水分，通过韧皮部运输糖等有机物。叶片气孔调节气体交换，也会影响水分散失。干旱时关闭气孔能减少失水，却也会限制二氧化碳进入。"),
    (("语言", "记忆", "抽象", "Language", "Memory", "Archive"), "学习能让个体根据经历改变行为。语言、文字和外部记录又使信息能够在个体之间传播。文化传播比遗传变化更快，但记录也可能丢失或出现错误。"),
    (("智能", "计算", "机器", "递归", "Intelligence", "Comput", "Machine"), "计算机用可定义的规则处理信息，机器学习则能从数据中调整模型。任务表现取决于算法、数据和计算资源。某项能力很强，不代表系统已经具备人类的全部认知能力。"),
    (("渗透", "盐", "泵", "Osmotic", "Salt Pump", "Vacuole"), "水能通过选择透过性的膜发生渗透。细胞通过调节离子和其他溶质，维持适合自身的水分平衡。环境盐度骤变时，细胞可能因吸水或失水而受损。"),
    (("毒", "免疫", "UV", "Shield", "Chelation"), "细胞可以通过屏障、修复和清除机制应对有害物质。防御效果取决于物质种类、剂量和暴露时间。具有某种抗性，并不意味着对所有毒物或辐射都免疫。"),
]

def display_names(table):
    source = open(CODEX_C, encoding="utf-8").read()
    block = source.split("static const CodexEntry " + table + "[] = {", 1)[1].split("};", 1)[0]
    return re.findall(r'\{\s*"([^"]+)"', block)

ECO_TEXT = {
    "PRIMITIVE": "生命需要与外界交换物质和能量。细胞边界能维持适合内部反应的环境，却也必须允许必要物质进出。生命最早如何把边界、代谢和遗传结合起来，仍是研究中的问题。",
    "PHOTOSYNTHETIC": "光合生物能把光能转成化学能，为许多食物网提供有机物。光照、水分和养分都会限制它们的生长。只有某些类型的光合作用会释放氧气。",
    "CHEMOSYNTHETIC": "化能自养微生物能利用无机物的氧化反应取能。它们把能量用于固定二氧化碳，制造有机物。这类初级生产可以发生在缺少阳光的环境中。",
    "HETEROTROPHIC": "异养生物依靠现成的有机物获取碳和能量。捕食、滤食和分解都是不同的取食方式。它们与生产者一起，参与生态系统的能量流动和物质循环。",
    "MULTICELLULAR": "多细胞生物可以通过细胞分工完成复杂任务。细胞之间需要传递信号，也需要调节各自的生长。复杂结构并不必然更适应环境，单细胞生物同样广泛存在。",
    "EXTREMOPHILE": "有些生物适应高温、高盐或强酸等特殊环境。适应能力依赖特定的膜结构、蛋白质和代谢方式。适合一种环境的特征，换到另一种环境里可能反而成为负担。",
}
FANTASY = "这张卡描述的是游戏中的幻想生命，并非已发现的物种。现实中的生命仍需要能量供应和物质交换。改变物理常数或摆脱热力学约束的能力，目前没有实验证据。"

def topic(name):
    lower = name.lower()
    for keys, text in TOPICS:
        if any(key.lower() in lower for key in keys):
            return text
    return None

def compose_species(i, name, phase, eco, kname="", kdesc=""):
    # 终局名称不能因带“孢子”“神经”等词就被当作真实物种。
    if phase >= 11 or any(k in name for k in ("虚空", "超越", "奇点", "宇宙织体")):
        return FANTASY
    return topic(name) or ECO_TEXT[eco]

def compose_mutation(i, name, desc, nums):
    if any(k in name.lower() for k in ("维度", "时间", "熵反转", "虚空", "欧米伽", "终局", "超越", "multiverse", "cosmic", "warp", "entropy reversal", "dimension", "omega", "void", "transcend")):
        return FANTASY.replace("幻想生命", "幻想能力").replace("物种", "生物机制")
    return topic(name) or "突变是遗传物质发生的变化，不是生物按需要主动选择的升级。它可能来自复制误差，也可能受到辐射等因素影响。自然选择会影响变异在种群中传播的机会，但不会保证每次变化都有益。"

def parse_keystones():
    src = open(SPECIES_C, encoding="utf-8-sig", errors="replace").read()
    seg = src[src.index("static const SpeciesKeystone"):]
    pat = re.compile(r'\{\s*"([^"]*)"\s*,\s*"([^"]*)"')
    return [(m.group(1), m.group(2)) for m in pat.finditer(seg)]

def parse_species():
    src = open(SPECIES_C, encoding="utf-8-sig", errors="replace").read()
    seg = src[src.index("static const SpeciesDef k_species"):src.index("static const SpeciesKeystone")]
    pat = re.compile(r'"([^"]+)"\s*,\s*"[^"]*"\s*,\s*\n\s*(\d+),\s*ECO_(\w+)')
    ks = parse_keystones()
    out = []
    for i, m in enumerate(pat.finditer(seg)):
        kname, kdesc = ks[i] if i < len(ks) else ("", "")
        out.append((i, m.group(1), int(m.group(2)), m.group(3), kname, kdesc))
    return out

def parse_mutations():
    src = open(EVO_C, encoding="utf-8-sig", errors="replace").read()
    seg = src[src.index("static const MutationDef k_mutations"):]
    pat = re.compile(r'\{\s*"([^"]+)"\s*,\s*"([^"]*)"\s*,\s*\n\s*([0-9.]+),\s*([0-9.]+),\s*([0-9.]+),\s*([0-9.]+),\s*([0-9.]+),\s*([0-9.]+)')
    out = []
    for i, m in enumerate(pat.finditer(seg)):
        nums = [float(m.group(k)) for k in range(3, 9)]
        out.append((i, m.group(1), m.group(2), nums))
    return out[:282]

def c_escape(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')

def main():
    sp = parse_species()
    mu = parse_mutations()
    print("species", len(sp), "mutations", len(mu))
    assert len(sp) == 264 and len(mu) == 282, "解析数量不符"

    sp_names = display_names("species")
    mu_names = display_names("mutations")
    assert len(sp_names) == len(sp) and len(mu_names) == len(mu)
    sp_texts = [compose_species(i, sp_names[i] + " " + n, phase, eco, kn, kd) for i, n, phase, eco, kn, kd in sp]
    mu_texts = [compose_mutation(i, mu_names[i] + " " + n, d, nums) for i, n, d, nums in mu]

    additions = [
        (("光合", "叶绿", "蓝细菌"), "光合作用固定的碳还能沿着食物网传递给其他生物。"),
        (("真菌", "菌根", "地衣", "共生"), "共生关系也有维持成本，并不意味着双方在所有环境下都受益。"),
        (("膜", "运输", "通道"), "细胞还需要调节离子浓度，才能维持内部环境的稳定。"),
        (("DNA", "遗传", "突变", "基因"), "变异能否遗传给后代，还取决于它发生的细胞和繁殖方式。"),
        (("幻想", "假说", "科幻"), "这些设定适合用来提出问题，不能替代现实中的实验和观测证据。"),
    ]
    def expand(text):
        extra = next((v for keys, v in additions if any(k in text for k in keys)),
                     "研究这些现象时，科学家会比较不同环境中的观测结果，并用实验检验解释。")
        return text + extra
    sp_texts = list(map(expand, sp_texts))
    mu_texts = list(map(expand, mu_texts))
    assert all(t.count("。") == 4 and len(t) <= 165 for t in sp_texts + mu_texts)

    lens = [len(t) for t in sp_texts] + [len(t) for t in mu_texts]
    print("len min/avg/max: %d / %.1f / %d" % (min(lens), sum(lens) / len(lens), max(lens)))

    block = []
    block.append("\n/* ---- v25 图鉴科普正文（由 tools/gen_codex_science.py 生成，勿手改） ---- */\n")
    block.append("static const char *const science_species[] = {\n")
    for t in sp_texts:
        block.append('    "%s",\n' % c_escape(t))
    block.append("};\n\nstatic const char *const science_mutations[] = {\n")
    for t in mu_texts:
        block.append('    "%s",\n' % c_escape(t))
    block.append("};\n\n")
    block.append("_Static_assert(COUNT_OF(science_species) == SPECIES_COUNT, \"每条物种都要有科普正文\");\n")
    block.append("_Static_assert(COUNT_OF(science_mutations) == MUTATION_COUNT, \"每条突变都要有科普正文\");\n\n")
    block.append("""const char *codex_science(CodexKind kind, int id)
{
    if (kind == CODEX_SPECIES) {
        return (id >= 0 && id < COUNT_OF(science_species)) ? science_species[id] : "";
    }
    if (kind == CODEX_MUTATION) {
        return (id >= 0 && id < COUNT_OF(science_mutations)) ? science_mutations[id] : "";
    }
    return "";
}
""")

    with open(CODEX_C, "rb") as source:
        newline = "\r\n" if b"\r\n" in source.read() else "\n"
    text = open(CODEX_C, encoding="utf-8").read()
    marker = "\n/* ---- v25 图鉴科普正文"
    if marker in text:
        text = text[:text.index(marker)]
    text = text.rstrip("\n") + "\n" + "".join(block)
    open(CODEX_C, "w", encoding="utf-8", newline=newline).write(text)
    print("appended to codex.c:", os.path.getsize(CODEX_C), "bytes")

if __name__ == "__main__":
    main()
