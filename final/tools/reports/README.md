# 当前数值验收工具

- `design.csv` / `design.lock`：正式验收目标与指纹。
- `observed.csv`：最近一次正式 1000 种子实测摘要，清理时保持原样。
- `run_report.py`：运行 `build/demo_b.exe`，生成当前批次 CSV 并调用验收汇总。
- `make_report_table.py`：将原始批次汇总为 `build/reports/acceptance.json` 和正式实测摘要。
- `gate_check.py` / `compare_strategy.py`：门槛检查与策略比较。
- `gen_api_doc.py` / `gen_constants.py`：维护当前设计文档的接口与常量。

从根目录执行 `mingw32-make report`，默认三批各 1000 种子；探索批次可用 `TOL_EXPLORE_N` 调整。只做流水线冒烟时应同时指定 `TOL_BATCH_N`、`TOL_EXPLORE_N` 和 `TOL_OBSERVED_PATH`，将实测摘要定向到 build 下，避免覆盖正式记录。`TOL_REPORT_DIR` 可覆盖原始批次与 JSON 的输出目录。

历史轮次生成器与网页报告已移除；早期记录可从 Git 历史追溯。数值模拟器位于 `tools/balance_sim.c`，它使用规则层与简化控制策略，不能替代正式客户端试玩。
