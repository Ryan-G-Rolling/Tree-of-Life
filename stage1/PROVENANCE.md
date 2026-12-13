# 第一阶段版与完整版本的对应关系

本目录是 2026-12-11 从当前完整版本裁剪出的第一阶段原型，不是对历史提交日期的复原。
源基线：`7eda44a1650feab415416960d046120ab7f3280e`。完整工程在并列的 final/ 目录，两者分别构建。

- A：game/economy/save 沿用原实现；game 增加基础动作白名单并停用限时奖励推进。
- B：五个物种（ID 0–4）、八个突变（ID 0–7）、常态海洋和全球变暖（ID 0–1）。
  表项数值、分化前置、固定步、价格和产率公式沿用基线。保留四条低阶共振。
- C：沿用 1280×720 画布、原配色与三类生物插画，重新整理成基础主页面和两个选择面板。
  仍使用 ui_init/ui_update/ui_render/ui_shutdown 和 GameAction/ActionResult 接口。
- 共享枚举保留原 ID，数组上限与结构布局保留，便于对照源码。
  legacy/prestige/buffs 等依赖保留作公式链接所需的扩展接口，第一阶段不开放其操作。
- 单槽存档仅在本目录 saves/stage1.sav；magic 与 SAVE_VERSION=1001 独立，
  不导入、不读取完整版个人数据目录；读档拒绝未开放内容与永久升级。
- stage1 内的制作人员字段和报告成员信息由用户填写；不推断身份或个人经历。

## 基线文件 SHA256（Git 中存储的 UTF-8 文本）

| 原路径 | SHA256 |
| --- | --- |
| `include/game_types.h` | `12904537c83180680d2af9e48b289e144d05cc9b24c023ad0170f53283ef6a70` |
| `include/game.h` | `557c2faeaae4149d3c26ace0612d288610f2721091697ac549a944e9feee20a3` |
| `include/economy.h` | `ae028e77f9fb4359558fa0dfb282b69166c5476579ead78861a5c84c51694fa6` |
| `include/save.h` | `7065234ea6d9c6074d4dc02217d35e7f751ac1b04b85e8b05c9b72e1a655327e` |
| `include/user_io.h` | `ae79a91fc64eda05f5953c44bb07d835e89f70046d69cf694ab83ae0e7724124` |
| `include/evolution.h` | `4101b3621dc4233547d951bbfae8f7684d975e8ec0ecafbd657564dbd3b84c4a` |
| `include/environment.h` | `f8c1c316666c5f0040019a06281df020fba98cf0aa4b4f888217526ddd4401c4` |
| `include/legacy.h` | `d37c39c7eaa6ff7f6652c9afe4aa3222e0ac2d8f6f1effbe9b0e3c23b4533447` |
| `include/buffs.h` | `f389e9237fec4d221e7f7288bda21a6a61d6ca881e1844e51d085d51de2719d0` |
| `src/game_internal.h` | `e1c6378e4bc6cf34d9b85117335eded97721fc76fc43813e11e0fc164382b0c9` |
| `src/game.c` | `24e0e3b1050d8d428476e0ae72a0082ca3d40fe581e0d5145358c27c4174ce33` |
| `src/economy.c` | `505adcd1bdc54ea225ebdb444e262c844af76a31a8270a1522fa14455add986e` |
| `src/save.c` | `d6eb301029a675fc4adf47a06f3dacac681c37d12fccef6464ca60c104a4f458` |
| `src/species.c` | `b5609798a7ca058d11e42e189af482f5f855137945c4c1f0ea0446d2cc237418` |
| `src/evolution.c` | `c6385fe538cb74fb3d169d702797d8738d7204689207ab3e5cb2c140b69a3a7a` |
| `src/environment.c` | `e7899243bba4e8d6fb8ae5848b61407301a5d51e5730ee064e5e7d20f833f9d3` |
| `src/prestige.c` | `b22710cf6b4c549f3b0843373e8a3fb0d2563c5d119720db8e41bd08925b2fd3` |
| `src/legacy.c` | `9c9f18f7c318431b707c0e582cbee9617d4137944d6ea848348393e2bf3d6920` |
| `src/buffs.c` | `26efd500c797f02c97f258390b0672f186d2ad05175ee6464f25af36fa8a142e` |
| `data/balance.h` | `91b68e6075b0e1c393b68122f2b225d85d9dd9663928e241733437b1bd66d91e` |
