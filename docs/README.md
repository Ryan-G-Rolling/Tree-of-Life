# 项目文档

当前实现以根目录 `src/`、`include/`、`data/` 为准，使用与构建说明见 [README](../README.md)，最近改动和验收边界见 [工作日志](../WORK_LOG.md)。

## 设计依据

- [项目介绍与完整玩法](00-项目介绍与完整玩法.md)
- [三人分工与接口约定](01-三人分工与接口约定.md)
- [数据与计算规则](02-数据与计算规则.md)
- [视觉设计记录](art/01-visual-identity.md)
- [氛围设计记录](art/02-atmosphere.md)
- [课程原始要求、第一阶段模板与最初方案](coursework/README.md)

上述文档包含开发阶段的约定与历史方案；与现状不一致时，以当前源码、根目录 README 和最新工作日志为准。未再保留旧版原图、备份图和截图拼版。

## 历史记录

- [v14 变更说明](CHANGELOG-v14.md)
- [v16 变更说明](CHANGELOG-v16.md)
- [v19 变更说明](CHANGELOG-v19.md)
- [旧版开发说明快照](history/README-development.md)
- [工作区清理记录](history/cleanup-2026-11-30.md)
- [第一轮概念提示词](history/ui-concepts-round-1.txt)、[第二轮概念提示词](history/ui-concepts-round-2.txt)

当前数值验收保留 `tools/reports/design.csv`、`design.lock`、`observed.csv`。旧网页报告及各历史轮次生成脚本已删除；新的批次 CSV 和 JSON 报告统一输出到 `build/reports/`。
