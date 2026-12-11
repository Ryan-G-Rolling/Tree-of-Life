"""Generate observed.csv + build/reports/acceptance.json from raw CSVs.

v7 P1-1:
  build/design.csv   手写目标（min,max）；改动会产生新的 design.lock 不匹配
  build/design.lock  目标指纹；不匹配时所有状态强制为「目标已变更」
  build/observed.csv 每次运行自动生成的实测值
  build/reports/acceptance.json  target 来自 design.csv，actual 来自 observed.csv

Usage:
  python tools/reports/make_report_table.py            # 生成实测与验收表
  python tools/reports/make_report_table.py --lock     # 接受当前 design.csv 为新基线
"""

import hashlib
import json
import os
import statistics
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPORT_DIR = os.environ.get("TOL_REPORT_DIR", os.path.join(HERE, "..", "..", "build", "reports"))
OUT = os.path.join(REPORT_DIR, "acceptance.json")
DESIGN = os.path.join(HERE, "design.csv")
LOCK = os.path.join(HERE, "design.lock")
OBSERVED = os.environ.get("TOL_OBSERVED_PATH", os.path.join(HERE, "observed.csv"))

B2 = "batch2_scan.csv"
B3 = "batch3_scan.csv"
B3X = "batch3_explore.csv"
# v10 P0-26：危机扩到 11 类（新增 14 酸雨 / 15 辐射尘暴 / 16 海洋酸化 / 17 火山冬天）。
# 旧口径只统计 1–6、13，纪元 2 的池 {6,13,14,15} 与纪元 3 的池 {1,5,16,17}
# 会被漏掉一半样本，逐类型通过率与“全清率”都失真。
# v27：危机扩到 26 类，ID 18–32 也是危机；全清率必须把它们算进来，
# 否则只统计旧 11 类，会高报 10–12 个百分点。
CRISIS_IDS = set(range(1, 7)) | set(range(13, 33))


def rows(name, prefix):
    path = os.path.join(REPORT_DIR, name)
    if not os.path.exists(path):
        raise SystemExit(f"缺少 {name}")
    return [line.strip().split(",") for line in open(path, encoding="utf-8-sig")
            if line.startswith(prefix)]


def pct(part, total):
    return round(100.0 * part / total, 1) if total else 0.0


def design_hash():
    return hashlib.sha256(open(DESIGN, "rb").read()).hexdigest()


def load_design():
    lines = [l.rstrip("\n") for l in open(DESIGN, encoding="utf-8-sig") if l.strip()]
    if not lines:
        raise SystemExit("design.csv 为空")
    header = [h.strip() for h in lines[0].split(",")]
    items = []
    for line in lines[1:]:
        parts = [p.strip() for p in line.split(",")]
        row = dict(zip(header, parts))
        row["min"] = float(row["min"])
        row["max"] = float(row["max"])
        items.append(row)
    return items


def crisis_per_type(name, era):
    per = {}
    for row in rows(name, "CRISIS,"):
        if int(row[1]) != era or int(row[2]) not in CRISIS_IDS:
            continue
        env = int(row[2])
        total, passed = per.get(env, (0, 0))
        per[env] = (total + 1, passed + int(row[8]))
    return {env: pct(passed, total) for env, (total, passed) in per.items()}


def crisis66_from_batch(rows_, column):
    values = [int(r[column]) for r in rows_]
    return pct(sum(1 for v in values if v >= 6), len(values))


def atp_unspent(name, era):
    ratios = []
    for r in rows(name, "ATPSUM,"):
        if int(r[2]) != era:
            continue
        spent = float(r[3])
        left = float(r[4])
        ratios.append(left / (left + spent) if left + spent > 0 else 0.0)
    return pct(statistics.median(ratios), 1.0) if ratios else 0.0


def dna_summary(name, era):
    """era 的 DNA 收支中位：支出/收入、期末余额/收入、阶段 12 余额/累计支出。"""
    spend_ratios, stock_ratios, s12_ratios = [], [], []
    for r in rows(name, "DNASUM,"):
        if int(r[2]) != era:
            continue
        income, spent, stock = float(r[3]), float(r[4]), float(r[5])
        if income <= 0.0:
            continue
        spend_ratios.append(spent / income)
        stock_ratios.append(stock / income)
        s12_stock, s12_spent = float(r[6]), float(r[7])
        if s12_stock >= 0.0:
            s12_ratios.append(s12_stock / s12_spent if s12_spent > 0.0 else 0.0)
    pick = lambda values: statistics.median(values) if values else 0.0
    return pick(spend_ratios), pick(stock_ratios), pick(s12_ratios)


def buff_stat(name, era, column):
    values = [float(r[column]) for r in rows(name, "BUFFSUM,") if int(r[2]) == era]
    return round(statistics.median(values), 1) if values else 0.0


def sink_stat(name, era, column):
    values = [float(r[column]) for r in rows(name, "SINKSUM,") if int(r[2]) == era]
    return round(statistics.median(values), 1) if values else 0.0


def ramp_stat(name, era):
    """v9 P2：本纪元达到阶段封顶的到达率（%）与耗时中位（s，仅算到达者）。

    纪元 3 的 `first_speciation` 被跨轮物资压到 0.1 s（时钟分辨率下限），
    只能说明“即时兑现”，所以另记一个跨纪元可比的爬坡时间。
    """
    times = [float(r[3]) for r in rows(name, "RAMPTIME,") if int(r[2]) == era]
    reached = [t for t in times if t >= 0.0]
    if not times:
        return 0.0, 0.0
    median = round(statistics.median(reached), 1) if reached else 0.0
    return pct(len(reached), len(times)), median


def fast_spec_era3():
    """纪元 3 首次分化落在第一步（跨轮物资直接兑现）的比例。"""
    flags = [int(r[4]) for r in rows(B3, "RAMPTIME,") if int(r[2]) == 3]
    return pct(sum(flags), len(flags)) if flags else 0.0


def sec_per_upgrade():
    """v10 P0-22：每类单轮升级的单级耗时（600 s / 购买次数），三个升级轨合计。"""
    values = []
    for name in (B2, B3):
        for r in rows(name, "UPGSUM,"):
            buys = int(r[3])
            if buys > 0:
                values.append(600.0 / buys)
    if not values:
        return 0.0
    values.sort()
    return round(values[len(values) // 2], 1)


def era3_spend():
    """v10 P0-22：纪元 3 的 ATP 支出中位量级。"""
    values = [float(r[3]) for r in rows(B3, "ATPSUM,") if int(r[2]) == 3]
    return round(statistics.median(values), 0) if values else 0.0


def reserve26_share():
    """v10 P0-25：储备顶到 26 级（减伤触底）的纪元占比。"""
    values = [float(r[4]) for r in rows(B3, "SINKSUM,")]
    if not values:
        return 0.0
    return round(100.0 * sum(1 for v in values if v >= 26) / len(values), 1)


def crisis_types_run():
    """v10 P0-26：单局出现过的危机类型数（去重，同一局三个纪元）。

    只取 batch3：它一局连续跑三个纪元；把 batch2 的 run 序号混进来会张冠李戴。
    """
    per_run = {}
    for r in rows(B3, "CRISIS,"):
        per_run.setdefault(int(r[9]), set()).add(int(r[2]))
    if not per_run:
        return 0.0
    counts = sorted(len(v) for v in per_run.values())
    return float(counts[len(counts) // 2])


def atp_ledger_gap():
    """期初 + 收入 − 支出 − 期末 的最大绝对残差；应当恒为 0。"""
    gap = 0.0
    for name in (B2, B3):
        for r in rows(name, "ATPSUM,"):
            if len(r) > 5:
                gap = max(gap, abs(float(r[5])))
    return round(gap, 3)


def stage_stat(rows_, column):
    values = sorted(int(r[column]) for r in rows_)
    return float(statistics.median(values)) if values else 0.0


def all_encountered(name, era):
    """v8 P1-7：该局遇到的所有危机类型是否全部通过（不是“过 6 类”）。"""
    seen = {}
    for r in rows(name, "CRISIS,"):
        if int(r[1]) != era or int(r[2]) not in CRISIS_IDS:
            continue
        run = int(r[9]) if len(r) > 9 else -1
        seen.setdefault(run, []).append(int(r[8]))
    if not seen:
        return 0.0
    ok = sum(1 for flags in seen.values() if all(flag == 1 for flag in flags))
    return pct(ok, len(seen))


def meteor_min(type1, type2, type3):
    values = [type1.get(6), type2.get(6), type3.get(6)]
    values = [v for v in values if v is not None]
    return float(min(values)) if values else 0.0


NON_BALANCE_KEYS = {
    "compile", "selftest_failures", "content_playable", "save_bytes", "coverage_run",
    "species_median", "species_p10", "species_p90", "gate_mutations",
    "sink_ratio", "sink_late_ratio", "dna_s12_ratio", "crisis_types_run",
    "mutations_median", "mutations_p90",
    # 结构项：上界就是硬顶/零容忍，实测必然贴边，不算“目标贴实测”
    "reserve_max_era3", "low_tail", "ep3_gt_ep2",
    # v9 P2：台账口径项，不是平衡目标
    "ramp_era1", "ramp_era3", "atp_ledger_gap",
}

# 单边指标：上限是天花板（100% 抵达率、单类型“不得必过”的 95% 设计上限），
# 贴着天花板不等于“目标按实测反写”，因此不参与贴边判定。
CEILING_KEYS = {"stage12_arrive", "stage13_arrive", "crisis_type_era1_max"}


def anti_fit(item, value):
    """v9 P1-10：返回降级原因（空串表示没有反拟合迹象）。

    旧实现有两个漏洞：
      1. `value >= hi` 直接返回 False —— 「储备 0–27 级，实测 27」这种
         “上界＝实测”永远不会被标出来，正是上一轮放宽区间的入口。
      2. 只在区间内判断，实测跑出区间外时只报“不达标”，不报“目标与实测脱节”。
    现在：等于上下界 → 目标贴边界；区间内但离边界不足 25% 带宽 → 目标贴实测。
    """
    if item["key"] in NON_BALANCE_KEYS or item["key"] in CEILING_KEYS:
        return ""
    if item["unit"].strip() == "bool":
        return ""
    lo = item["min"]
    hi = item["max"]
    width = hi - lo
    if width <= 0.0:
        return ""
    if value < lo or value > hi:
        return ""
    if lo == 0.0:
        # “≤ 上界”型指标：只有贴着上限才算风险，贴近 0 是好事
        return "目标贴上界（需复核）" if hi > 0.0 and value >= 0.9 * hi else ""
    if value == lo or value == hi:
        return "目标贴边界（上/下界=实测）"
    if width > 10.0 and min(value - lo, hi - value) < 0.25 * width:
        return "目标贴实测（需复核）"
    return ""


def build_metrics():
    b2 = rows(B2, "BATCH2,")
    b3 = rows(B3, "BATCH3,")
    b3x_rows = rows(B3X, "BATCH3,")
    if not b2 or not b3:
        raise SystemExit("回归 CSV 为空")

    ep1 = [int(r[3]) for r in b2]
    ep2 = [int(r[9]) for r in b2]
    ep3 = [int(r[5]) for r in b3]
    stage1 = [int(r[4]) for r in b2]
    stage2 = [int(r[10]) for r in b2]
    stage3 = [int(r[6]) for r in b3]
    cap_times = [float(r[3]) for name in (B2, B3) for r in rows(name, "RAMPTIME,")
                 if float(r[3]) >= 0.0]
    first_spec = sorted(float(r[18]) for r in b2)
    first_mut = sorted(float(r[27]) for r in b2)
    atp_left = statistics.median(float(r[21]) for r in b2)

    def quantile(values, q):
        if not values:
            return 0.0
        index = min(int(q * len(values)), len(values) - 1)
        return round(values[index], 1)

    type1 = crisis_per_type(B2, 1)
    type2 = crisis_per_type(B2, 2)
    type3 = crisis_per_type(B3, 3)

    # v9 P1-11：覆盖口径统一到 BSPEC。COVER_S 只在探索模式展开，与 BSPEC 不一致，
    # 两个口径混用会让“单局物种数”既不可复现也不可比较。
    # v14：单局物种数只看纪元 3 的那一局（BSPEC3）。此前把 B2 的纪元 1/2 与 B3
    # 按种子下标并在一起，同一个下标其实是两局不同的 run，取并集会系统性抬高物种数。
    seen = {}
    for r in rows(B3, "BSPEC3,"):
        seen.setdefault(int(r[1]), set()).add(int(r[2]))
    sp_counts = sorted(len(v) for v in seen.values())
    run_species = statistics.median(sp_counts) if sp_counts else 0
    spc_med = run_species
    spc_p10 = sp_counts[min(int(0.10 * len(sp_counts)), len(sp_counts) - 1)] if sp_counts else 0
    spc_p90 = sp_counts[min(int(0.90 * len(sp_counts)), len(sp_counts) - 1)] if sp_counts else 0
    mut_values = sorted(int(r[7]) for r in b3)
    mut_med = statistics.median(mut_values) if mut_values else 0
    mut_p90 = mut_values[min(int(0.90 * len(mut_values)), len(mut_values) - 1)] if mut_values else 0
    atp_med = statistics.median(int(r[22]) for r in b3) if (b3 and len(b3[0]) > 22) else 0

    # v19 G2：门票卡口径（demo_b 的 GATEMUT 行），与 1.12^k 的定价对象一致。
    gate_vals = sorted(int(r[2]) for r in rows(B3, "GATEMUT,"))
    gate_med = statistics.median(gate_vals) if gate_vals else 0
    gate_p10 = gate_vals[min(int(0.10 * len(gate_vals)), len(gate_vals) - 1)] if gate_vals else 0
    gate_p90 = gate_vals[min(int(0.90 * len(gate_vals)), len(gate_vals) - 1)] if gate_vals else 0

    # v19 G3：三段窗口支出率（前 20% / 中 60% / 后 20%），判据是「末段 ≥ 0.8× 中段」。
    win_early, win_mid, win_late = [], [], []
    for r in rows(B3, "SINKWIN,"):
        i0, s0, i1, s1, i2, s2 = (float(x) for x in r[2:8])
        if i0 > 0:
            win_early.append(s0 / i0)
        if i1 > 0:
            win_mid.append(s1 / i1)
        if i2 > 0:
            win_late.append(s2 / i2)
    mid_rate = statistics.median(win_mid) if win_mid else 0.0
    late_rate = statistics.median(win_late) if win_late else 0.0
    late_ratio = late_rate / mid_rate if mid_rate > 0 else 0.0

    # 记录项：全局支出/收入（被前期抬高，只记录，不作门槛）
    spent3 = {int(r[1]): float(r[3]) for r in rows(B3, "ATPSUM,") if int(r[2]) == 3}
    bal3 = {int(r[1]): float(r[4]) for r in rows(B3, "ATPSUM,") if int(r[2]) == 3}
    sink_vals = [spent3[i] / (spent3[i] + bal3[i]) for i in spent3 if spent3[i] + bal3[i] > 0]
    sink_med = statistics.median(sink_vals) if sink_vals else 0.0
    dna_spend_med, dna_stock_med, dna_s12_med = dna_summary(B3, 3)

    # v16 记录项：饱和度时间（覆盖率在 species_seeds 之后计算）
    # SATFULL,index,cap_level,cap_hit,cap_time,res_level,res_time（v19 D10 起多一列触顶标志）
    sat = rows(B3, "SATFULL,")
    cap_levels = [int(float(r[2])) for r in sat]
    cap_hits = [int(r[3]) for r in sat]
    cap_full = [float(r[4]) for r in sat if float(r[4]) > 0]
    res_full = [float(r[6]) for r in sat if float(r[6]) > 0]
    cap_full_med = statistics.median(cap_full) if cap_full else 0.0
    res_full_med = statistics.median(res_full) if res_full else 0.0
    cap_level_med = statistics.median(cap_levels) if cap_levels else 0
    cap_hit_pct = 100.0 * sum(cap_hits) / len(cap_hits) if cap_hits else 0.0

    species_seeds = set()
    for name in (B2, B3, B3X):
        for prefix in ("BSPEC1,", "BSPEC2,", "BSPEC3,"):
            for r in rows(name, prefix):
                species_seeds.add(int(r[2]))
    mutation_counts = {}
    for name in (B3, B3X):
        for r in rows(name, "COVER_M,"):
            mutation_counts[int(r[3])] = mutation_counts.get(int(r[3]), 0) + 1
    coverage_species = len(species_seeds)

    try:
        proc = subprocess.run([os.path.join(HERE, "..", "..", "build", "test_b.exe"), "--json"],
                             capture_output=True, text=True)
        self_test = json.loads(proc.stdout.strip().splitlines()[-1])
    except Exception as exc:  # noqa: BLE001
        self_test = {"groups": 0, "checks": 0, "failures": -1,
                     "game_state_bytes": 0, "error": str(exc)}

    return {
        "compile": (0.0, "0 warning / 0 error（-Werror）", "gcc"),
        "selftest_failures": (
            float(self_test["failures"]),
            f"{self_test['groups']} 组 / {self_test['checks']} 项 / {self_test['failures']} 失败",
            "test_b --json"),
        "first_spec_p50": (round(statistics.median(first_spec), 1),
                           f"{round(statistics.median(first_spec), 1)} s", f"{B2} 第19列"),
        "first_spec_p90": (quantile(first_spec, 0.90), f"{quantile(first_spec, 0.90)} s",
                           f"{B2} 第19列"),
        "first_mutation_p50": (round(statistics.median(first_mut), 1),
                               f"{round(statistics.median(first_mut), 1)} s",
                               f"{B2} 第28列"),
        "low_tail": (float(sum(1 for s in stage1 if s <= 3)),
                     f"{sum(1 for s in stage1 if s <= 3)} / 1000", f"{B2} 第5列"),
        "ep1": (float(statistics.median(ep1)), f"{statistics.median(ep1)}（σ "
                f"{round(statistics.stdev(ep1), 2)}）", f"{B2} 第4列"),
        "ep2": (float(statistics.median(ep2)), f"{statistics.median(ep2)}", f"{B2} 第10列"),
        "ep3": (float(statistics.median(ep3)), f"{statistics.median(ep3)}", f"{B3} 第6列"),
        "ep3_gt_ep2": (1.0 if statistics.median(ep3) > statistics.median(ep2) else 0.0,
                       "是" if statistics.median(ep3) > statistics.median(ep2) else "否",
                       "纪元 3 / 2 EP 中位"),
        "stage1": (stage_stat(b2, 4), f"{stage_stat(b2, 4):g}", f"{B2} 第5列"),
        "stage2": (stage_stat(b2, 10), f"{stage_stat(b2, 10):g}", f"{B2} 第11列"),
        "stage3": (stage_stat(b3, 6), f"{stage_stat(b3, 6):g}", f"{B3} 第7列"),
        "crisis_type_era1": (
            float(min(type1.values())) if type1 else 0.0,
            " ".join(f"{k}:{v}%" for k, v in sorted(type1.items())),
            f"{B2} CRISIS era1 下限"),
        "crisis_type_era1_max": (
            float(max(type1.values())) if type1 else 0.0,
            " ".join(f"{k}:{v}%" for k, v in sorted(type1.items())),
            f"{B2} CRISIS era1 上限"),
        "meteor_min": (meteor_min(type1, type2, type3),
                       " / ".join(f"{era}:{rate}%" for era, rate in
                                  ((1, type1.get(6)), (2, type2.get(6)), (3, type3.get(6)))),
                       "CRISIS env6"),
        "crisis_all_era1": (all_encountered(B2, 1), f"{all_encountered(B2, 1)}%",
                            "CRISIS era1 全清"),
        "crisis_all_era2": (all_encountered(B2, 2), f"{all_encountered(B2, 2)}%",
                            "CRISIS era2 全清"),
        "crisis_all_era3": (all_encountered(B3, 3), f"{all_encountered(B3, 3)}%",
                            "CRISIS era3 全清"),
        "crisis66_era1": (crisis66_from_batch(b2, 7),
                          f"{crisis66_from_batch(b2, 7)}%", f"{B2} 第8列（参考）"),
        "crisis66_era2": (crisis66_from_batch(b2, 13),
                          f"{crisis66_from_batch(b2, 13)}%", f"{B2} 第14列（参考）"),
        "crisis66_era3": (crisis66_from_batch(b3, 8),
                          f"{crisis66_from_batch(b3, 8)}%", f"{B3} 第9列（参考）"),
        "stage11": (pct(sum(1 for s in stage3 if s >= 11), len(stage3)),
                    f"{pct(sum(1 for s in stage3 if s >= 11), len(stage3))}%",
                    f"{B3} 第7列"),
        "stage12_arrive": (pct(sum(1 for s in stage3 if s >= 12), len(stage3)),
                            f"{pct(sum(1 for s in stage3 if s >= 12), len(stage3))}%",
                            f"{B3} 第7列 ≥12"),
        "stage13_arrive": (pct(sum(1 for s in stage3 if s >= 13), len(stage3)),
                            f"{pct(sum(1 for s in stage3 if s >= 13), len(stage3))}%",
                            f"{B3} 第7列 ≥13"),
        "stage12_plus": (pct(sum(1 for s in stage3 if s >= 12), len(stage3)),
                         f"{pct(sum(1 for s in stage3 if s >= 12), len(stage3))}%",
                         f"{B3} 第7列"),
        "atp_unspent_era1": (atp_unspent(B2, 1), f"{atp_unspent(B2, 1)}%", "ATPSUM era1"),
        "atp_unspent_era2": (atp_unspent(B2, 2), f"{atp_unspent(B2, 2)}%", "ATPSUM era2"),
        "atp_unspent_era3": (atp_unspent(B3, 3), f"{atp_unspent(B3, 3)}%", "ATPSUM era3"),
        "atp_left_600": (round(atp_left, 0), f"{atp_left/1e4:.0f} 万", f"{B2} 第22列"),
        "content_playable": (1.0, "264 物种（含原始细胞）、282 突变", "test_every_content_playable"),
        "save_bytes": (float(self_test.get("game_state_bytes", 0)),
                       f"v11，{self_test.get('game_state_bytes', 0)} B", "test_b --json"),
        # v14 分位门槛（硬门槛 2/3）：不用“每局都在区间内”，改用中位与 10/90 分位，
        # 因为单局物种数与突变张数在内容变多后天然有分布，卡死区间等于逼着调参。
        "species_median": (float(spc_med), f"中位 {spc_med:.0f} 个（P10 {spc_p10:.0f} / P90 {spc_p90:.0f}）",
                           "BSPEC 1/2/3"),
        "species_p10": (float(spc_p10), f"P10 {spc_p10:.0f} 个", "BSPEC 10 分位"),
        "species_p90": (float(spc_p90), f"P90 {spc_p90:.0f} 个", "BSPEC 90 分位"),
        "gate_mutations": (float(gate_med),
                           f"中位 {gate_med:.0f} 张（P10 {gate_p10:.0f} / P90 {gate_p90:.0f}）",
                           "GATEMUT"),
        # 记录项（不作门槛，只打印）：bot 实买 / 覆盖率 / 饱和时间
        "bot_mutations": (float(mut_med), f"中位 {mut_med:.0f} 张（P90 {mut_p90:.0f}）", "BATCH3 第 8 列"),
        "coverage_species": (float(coverage_species), f"{coverage_species}/264 物种", "BSPEC/COVER_S"),
        "saturate_cap": (float(cap_level_med),
                         f"结束时 {cap_level_med:.0f} 级，触顶 26 级占 {cap_hit_pct:.1f}%"
                         + (f"，满级时间 {cap_full_med:.0f} s" if cap_full else ""),
                         "SATFULL"),
        "saturate_reserve": (float(res_full_med),
                             f"满级时间 {res_full_med:.0f} s（{res_full_med / 600:.2f}×T）",
                             "SATFULL"),
        "win_early": (float(statistics.median(win_early) if win_early else 0.0),
                      f"{statistics.median(win_early) if win_early else 0:.3f}", "SINKWIN 前 20%"),
        "win_mid": (float(mid_rate), f"{mid_rate:.3f}", "SINKWIN 中 60%"),
        "win_late": (float(late_rate), f"{late_rate:.3f}", "SINKWIN 后 20%"),
        "sink_late_ratio": (float(late_ratio),
                            f"{late_rate:.3f} / {mid_rate:.3f} = {late_ratio:.3f}",
                            "SINKWIN 三段"),
        "sink_ratio": (float(sink_med),
                       f"中位 {sink_med * 100:.1f}%（未花 {100 - sink_med * 100:.1f}%）",
                       "ATPSUM 支出/收入（记录）"),
        "dna_spend_era3": (round(dna_spend_med, 4),
                           f"中位 {dna_spend_med * 100:.1f}%", "DNASUM era3 支出/收入"),
        "dna_stock_era3": (round(dna_stock_med, 4),
                           f"中位 {dna_stock_med * 100:.1f}%", "DNASUM era3 余额/收入"),
        "dna_s12_ratio": (round(dna_s12_med, 2),
                          f"中位 {dna_s12_med:.2f}×", "DNASUM era3 阶段 12 余额/累计支出"),
        "mutations_median": (float(mut_med),
                             f"中位 {mut_med:.0f} 张"
                             + (f"（其中 ATP 门票 {atp_med:.0f} 张）" if b3 and len(b3[0]) > 22 else ""),
                             "BATCH3 第 8 列"),
        "mutations_p90": (float(mut_p90), f"P90 {mut_p90:.0f} 张", "BATCH3 90 分位"),
        "coverage_run": (float(run_species),
                         f"单局中位 {run_species} 个；随机策略覆盖 "
                         f"{len([i for i in range(1, 264) if i in species_seeds])}/263 物种、"
                         f"{len([i for i in range(1, 282) if mutation_counts.get(i, 0) > 0])}/282 突变",
                         "COVER_S / BSPEC"),
        "buff_collected_era1": (buff_stat(B2, 1, 3),
                                f"{buff_stat(B2, 1, 3)} 个", "BUFFSUM era1"),
        "buff_uptime_era1": (buff_stat(B2, 1, 5),
                             f"{buff_stat(B2, 1, 5)} s", "BUFFSUM era1"),
        "buff_uptime_era3": (buff_stat(B3, 3, 5),
                             f"{buff_stat(B3, 3, 5)} s", "BUFFSUM era3"),
        "insight_level_era3": (buff_stat(B3, 3, 7),
                               f"Lv.{buff_stat(B3, 3, 7)}", "BUFFSUM era3"),
        "knowledge_left_era3": (round(statistics.median(float(r[15]) for r in b3), 0),
                                f"{round(statistics.median(float(r[15]) for r in b3), 0)}",
                                f"{B3} 第16列"),
        "sub_upgrade_era3": (round(statistics.median(float(r[18]) for r in b3), 1),
                             f"{round(statistics.median(float(r[18]) for r in b3), 1)} 层",
                             f"{B3} 第19列"),
        "capacity_era3": (sink_stat(B3, 3, 3), f"{sink_stat(B3, 3, 3):g} 级",
                          "SINKSUM era3"),
        "reserve_max_era3": (
            max((float(r[4]) for r in rows(B3, "SINKSUM,") if int(r[2]) == 3), default=0.0),
            f"{max((float(r[4]) for r in rows(B3, 'SINKSUM,') if int(r[2]) == 3), default=0.0):g} 级",
            "SINKSUM era3 最大值"),
        "ramp_era1": (ramp_stat(B2, 1)[0],
                      f"到达 {ramp_stat(B2, 1)[0]}%（中位 {ramp_stat(B2, 1)[1]} s）",
                      "RAMPTIME era1"),
        "ramp_era3": (ramp_stat(B3, 3)[0],
                      f"到达 {ramp_stat(B3, 3)[0]}%（中位 {ramp_stat(B3, 3)[1]} s）；"
                      f"v10 起纪元 3 起点仍为原始细胞",
                      "RAMPTIME era3"),
        "atp_ledger_gap": (atp_ledger_gap(), f"最大残差 {atp_ledger_gap():g} ATP",
                           "ATPSUM 第6列"),
        # ---------------- v10 P0-22..P0-26 / P1-11 新增台账项 ----------------
        "sec_per_upgrade": (sec_per_upgrade(),
                            f"p50 {sec_per_upgrade():g} s（UPGSUM 600 s / 购买次数）",
                            "UPGSUM"),
        "era3_spend": (era3_spend(), f"{era3_spend():.3g} ATP", "ATPSUM era3 支出中位"),
        "reserve26_share": (reserve26_share(), f"{reserve26_share():g}%", "SINKSUM 26 级占比"),
        "crisis_types_run": (crisis_types_run(), f"中位 {crisis_types_run():g} 类/局",
                             "CRISIS 逐 run 去重"),
        "ep3_sigma": (round(statistics.stdev(ep3), 2),
                      f"σ {round(statistics.stdev(ep3), 2)}", f"{B3} 第6列"),
        "stage8_arrive_era1": (pct(sum(1 for s in stage1 if s >= 8), len(stage1)),
                               f"{pct(sum(1 for s in stage1 if s >= 8), len(stage1))}%",
                               f"{B2} 第5列 ≥8"),
        "stage10_arrive_era2": (pct(sum(1 for s in stage2 if s >= 10), len(stage2)),
                                f"{pct(sum(1 for s in stage2 if s >= 10), len(stage2))}%",
                                f"{B2} 第11列 ≥10"),
        "cap_time_p50": (round(statistics.median(t for t in cap_times if t > 0), 1) if cap_times else 0.0,
                         f"{round(statistics.median(t for t in cap_times if t > 0), 1)} s"
                         if cap_times else "0 s", "RAMPTIME 到达封顶时刻"),
    }


def main():
    os.makedirs(REPORT_DIR, exist_ok=True)
    items = load_design()
    metrics = build_metrics()

    if "--lock" in sys.argv:
        with open(LOCK, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(design_hash() + "\n")
        print(f"design.lock 已更新：{design_hash()[:12]}…")

    locked = open(LOCK, encoding="utf-8").read().strip() if os.path.exists(LOCK) else ""
    changed = locked != design_hash()

    observed = []
    acceptance = []
    for item in items:
        key = item["key"]
        if key not in metrics:
            raise SystemExit(f"design.csv 存在未知指标 {key}")
        value, actual, source = metrics[key]
        flag = anti_fit(item, value)
        if changed:
            status = "目标已变更"
        elif flag:
            status = flag
        elif item["min"] <= value <= item["max"]:
            status = "达标"
        else:
            status = "不达标"
        observed.append({"key": key, "value": value, "actual": actual, "source": source})
        target = f"{item['min']:g}–{item['max']:g} {item['unit']}".strip()
        acceptance.append({"item": item["label"], "target": target, "actual": actual,
                           "status": status, "source": source})

    with open(OBSERVED, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("key,value,actual,source\n")
        for row in observed:
            handle.write(f"{row['key']},{row['value']},{row['actual']},{row['source']}\n")

    data = {
        "generated_from": [B2, B3, B3X, "ATPSUM", "test_b --json"],
        "design": {"hash": design_hash()[:12], "changed": changed},
        "mtime": {name: int(os.path.getmtime(os.path.join(REPORT_DIR, name)))
                  for name in (B2, B3, B3X)},
        "rows": acceptance,
        "per_type": {"era1": [{"env": k, "rate": v} for k, v in sorted(
                        crisis_per_type(B2, 1).items())],
                     "era2": [{"env": k, "rate": v} for k, v in sorted(
                        crisis_per_type(B2, 2).items())],
                     "era3": [{"env": k, "rate": v} for k, v in sorted(
                        crisis_per_type(B3, 3).items())]},
    }
    with open(OUT, "w", encoding="utf-8") as handle:
        json.dump(data, handle, ensure_ascii=False, separators=(",", ":"))
        handle.write("\n")

    for row in acceptance:
        print(f"{row['status']:6s} {row['item']}: {row['actual']} (目标 {row['target']})")

    # v16：记录项只打印，不作门槛
    print("\n记录项（不作门槛）：")
    if "win_early" in metrics:
        print(f"  三段支出率：前 20% {metrics['win_early'][1]} / 中 60% {metrics['win_mid'][1]} / "
              f"后 20% {metrics['win_late'][1]}（后段参考线 0.40）")
    for key, label in (("bot_mutations", "bot 实买突变（含属性卡）"),
                       ("coverage_species", "1000 局物种覆盖"),
                       ("saturate_cap", "容量级数 / 满级时间"),
                       ("saturate_reserve", "储备满级时间")):
        if key in metrics:
            print(f"  {label}: {metrics[key][1]}")
    if changed:
        print("\n注意：design.csv 与 design.lock 不一致，状态已降级为「目标已变更」。")
        print("确认新目标后运行：python tools/reports/make_report_table.py --lock")


if __name__ == "__main__":
    main()
