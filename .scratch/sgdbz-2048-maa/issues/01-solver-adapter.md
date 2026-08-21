# 01 — Solver 适配层与可复现算法构建

**What to build:** 项目能够从业务棋盘状态调用内置 2048 求解器，返回可执行方向或明确的无合法移动结果；算法构建不依赖项目外路径，也不会把诊断信息直接打印到 Agent 控制台。

**Blocked by:** None — can start immediately

**Status:** completed

- [x] 项目内固定的 2048-ai 源码快照可通过本项目 CMake 构建
- [x] 业务 `BoardState` 可转换为 2048-ai 位棋盘，游戏等级与算法 rank 保持同编号：`0 -> 0`、`1 -> rank 1 (名义值 2)`、一般地 `n -> rank n (名义值 2^n)`
- [x] 测试明确禁止把游戏等级 `n` 当作完整 tile 数值 `2^n` 再传入 `board_t`
- [x] `SolveResult` 可返回上、下、左、右或 `has_move=false`
- [x] 2048-ai 的方向编号和 stdout 诊断被 Solver Adapter 隔离
- [x] 无合法移动、非法等级、方向映射和算法初始化有自动化测试
- [x] 保留 2048-ai MIT 版权和来源说明
