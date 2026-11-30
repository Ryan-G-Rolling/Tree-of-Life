# -*- coding: utf-8 -*-
"""Run the 1000-seed B regression and regenerate the current JSON acceptance report.

用 Python 捕获 demo 的标准输出再落盘，避免 make recipe 里的 `>` 重定向
在某些 Windows shell 包装层下被吞掉。
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
DEMO = os.path.join(ROOT, "build", "demo_b.exe")
REPORT_DIR = os.environ.get("TOL_REPORT_DIR", os.path.join(ROOT, "build", "reports"))


def capture(args):
    proc = subprocess.run(args, capture_output=True, text=True, encoding="utf-8",
                          errors="replace")
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        raise SystemExit("demo failed: %s" % " ".join(args))
    return proc.stdout


def main():
    # v19 D9：候选池按 (物种, 已购前置位掩码) 缓存后，探索模式恢复到 v16 之前的量级，
    # 覆盖率回到 1000 局口径（此前为了绕开 9 倍耗时降到 300，两套口径不可比）。
    os.makedirs(REPORT_DIR, exist_ok=True)
    batch_n = os.environ.get("TOL_BATCH_N", "1000")
    explore_n = os.environ.get("TOL_EXPLORE_N", "1000")
    jobs = [
        ("batch2_scan.csv", ["--batch2", batch_n]),
        ("batch3_scan.csv", ["--batch3", batch_n]),
        ("batch3_explore.csv", ["--batch3", explore_n, "--explore"]),
    ]
    for name, args in jobs:
        text = capture([DEMO] + args)
        with open(os.path.join(REPORT_DIR, name), "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        print("wrote %s (%d lines)" % (name, text.count("\n")))
    for script in ("make_report_table.py",):
        proc = subprocess.run([sys.executable, os.path.join(HERE, script)], text=True)
        if proc.returncode != 0:
            raise SystemExit("%s failed" % script)
    return 0


if __name__ == "__main__":
    sys.exit(main())
