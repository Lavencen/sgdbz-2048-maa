# 03 — 单轮 Maa 操作闭环

**What to build:** 在 Maa Debug Controller 中执行 `2048_SolveStep` 时，Agent 能完成一轮“截图、识别棋盘、调用求解器、执行棋盘内滑动、等待稳定”，并在稳定棋盘后准备下一轮。

**Blocked by:** 01 — Solver 适配层与可复现算法构建; 02 — 棋盘识别回放

**Status:** completed

- [x] 自定义动作可从 Maa Context 获取截图并复用已加载资源
- [x] 识别得到的矩阵会传给 Solver，返回方向后才执行滑动
- [x] 四个方向的起点、终点和整条线段都通过缩放后的安全区域校验
- [x] 滑动持续时间和坐标按运行配置执行
- [x] 滑动后经过最小等待，并连续两次读到相同矩阵才判定稳定
- [x] 稳定性超时、截图失败、识别失败、求解失败和滑动失败都会停止当前任务
- [x] Maa Pipeline 入口只做一次页面门禁，之后进入自定义动作循环

**Verification:** `runtime_tests` and `maa_debug_replay_gate` passed in the Release CTest suite on 2026-08-21.
