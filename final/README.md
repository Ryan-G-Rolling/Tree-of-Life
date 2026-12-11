# 生命之树 · Tree of Life

C / raylib 5.5 生物进化增量游戏，当前 Windows x64 版本为 **0.1.0 Preview**。

## 两个版本的入口

| 用途 | 工程源码 | 运行与交付 |
| --- | --- | --- |
| 当前完整版本 | 本目录 `src/`、`include/`、`data/`、`assets/` | `PlayTreeOfLife.exe` / `deliverables/TreeOfLife.exe` |
| 第一阶段早期版 | 并列目录 `../stage1/` | `../stage1/TreeOfLife-Stage1.exe`；报告与提交包在 `../stage1/deliverables/` |

两版分别构建、分别保存进度。第一阶段从当前代码基线裁剪，模块接口、基础规则与视觉主题一脉相承；
范围和源码对应关系见 [第一阶段说明](../stage1/README.md) 与 [来源记录](../stage1/PROVENANCE.md)。
课程原始要求、空白模板及最初玩法方案集中在 [课程资料](../coursework/README.md)。
本 README 下文介绍的是当前完整版本。

## 试玩

- 双击根目录 `PlayTreeOfLife.exe`，启动 `deliverables/TreeOfLife.exe` 单文件版。
- 也可直接运行 `deliverables/TreeOfLife.exe`，无需外置字体、图片或音频。
- 资源目录版压缩包：`deliverables/Tree-of-Life-0.1.0-win-x64.zip`，解压后运行其中的 `treeoflife.exe`，保留旁边的 `assets/`。
- 程序使用 Windows 图形模式，不创建终端；含生命树图标及文件版本信息。

交付物与截图仅在本地 `deliverables/` 保存，不提交 Git。其他电脑从源码构建，或取得当前交付包后试玩。

## 当前功能

264 个物种、282 个突变、29 条共振、39 个环境事件；支持突变、分化、环境危机、纪元传承、谱系树、图鉴和 210 项成就（含白金）。

启动进入主菜单，提供继续、新游戏、三槽存档、收藏、设置、玩法说明和制作人员。三个槽各自保存资源、科技、纪元及传承升级；图鉴与成就归入共享生涯，新建或删除存档不会清空。成就取历史最佳进度，跨槽局内计数不相加。

Esc 优先关闭弹层，否则打开暂停菜单；暂停菜单及其子页面停止模拟，恢复不补算暂停收益。保存失败保留内存进度并明确提示，可重试或确认放弃后离开。

声音设置包含总音量、音乐、音效与静音；显示设置支持窗口/无边框全屏、自动或 SS 1/2/3 超采样。F2 静音，F11 全屏。空格采集，M 突变，V 分化，C 图鉴，T 谱系树，A 成就，B 领取奖励。

## 存档与兼容

当前游戏存档为 v11；Windows 数据统一存于 `%LOCALAPPDATA%/TreeOfLife/`。`saves/slot-1.sav` 至 `slot-3.sav` 保存进度，`slots.dat` 保存槽位信息，`career.dat` 保存共享生涯，`settings.dat` 保存设置。普通版与单文件版共用这些数据。

采用临时文件、校验、原子替换和最近有效备份；损坏或不兼容文件不自动覆盖。程序及标准根目录/交付目录的旧 `saves/treeoflife-v8.sav` 仅在内容兼容 v11 时导入空槽，去重且保留原件；更早版本不自动转换。

根目录 `saves/` 中已有的用户旧档保留，本次仓库整理不删除它们。

## 构建与检查

Windows 需要 MinGW-w64 GCC、make、windres 和 Python；`build.ps1` 准备 raylib 5.5 及本机中文字体。

```powershell
./build.ps1
mingw32-make dist          # 直接输出 deliverables/TreeOfLife.exe
mingw32-make test test-ui test-layout test-sfx test-app
python tools/validate_content.py
```

`make all` 生成开发用 `treeoflife.exe` 和图形启动器 `PlayTreeOfLife.exe`。自动测试程序保持控制台模式。测试产物放在 `build/`；清理时保留当前交付、用户存档和 `.local/deps`。

`tools/balance_sim.c` 是当前规则层数值模拟器，与正式游戏的控制层不同。`mingw32-make report` 运行默认 1000 种子的批次，原始 CSV 和 `acceptance.json` 写入 `build/reports/`；`tools/reports/design.csv`、`design.lock` 和 `observed.csv` 保留验收目标与最近一次正式实测记录。模拟结果不等同于完整客户端试玩。

命令行 `--w/--h/--ss` 仅当次覆盖显示设置；`--data-dir <隔离目录>` 用于隔离验收并禁用旧档导入；`--shot` 使用独立数据并导出截图，不接触玩家记录。图标重生成工具是 `tools/gen_app_icon.py`（仅该开发步骤需要 Pillow）。

## 目录与记录

- `src/`、`include/`、`data/`：唯一当前游戏实现与数据。
- `assets/`：当前运行资源及 Windows 图标/版本资源。
- `tests/`、`tools/`、`.github/`：现行回归、生成工具与 CI。
- `docs/`：设计说明；`docs/history/` 保存旧说明和清理记录。
- `../WORK_LOG.md`：仓库根目录的追加式项目工作日志，记录修改、验证、限制和同步状态。
- `deliverables/`：本地最新版程序、压缩包和截图。

旧网页报告、旧图片备份及过期脚本已从当前目录移除；原始内容仍可从 Git 历史追溯。历史说明不覆盖当前源码与本 README。

本机启动、存档和音频素材已验证；另一台实体电脑及实际外放听感尚待验收。
