# 05 — 端到端离线验收与真实设备门禁

**What to build:** 用 Maa Debug Controller 完成多轮离线回放和故障注入，验证脚本在真实设备前已经具备可观测、可停止、不会越界滑动的完整行为；通过后再提供 ADB 实机验证入口。

**Blocked by:** 04 — 任务生命周期、日志与终止语义

**Status:** completed

- [x] 三张现有截图和稳定状态序列可驱动至少一轮完整回放
- [x] 回放验证页面门禁、矩阵识别、Solver 方向、滑动安全区域和稳定等待
- [x] 注入识别歧义、非法方向、求解软超时、滑动失败和稳定性超时后，任务按预期停止并写日志
- [x] 注入无合法移动后记录 `game_over`，不被当作脚本错误
- [x] 回放输出包含可复核的 `run_id`、轮次和终止原因
- [x] 离线验收全部通过后，提供按实际分辨率检查缩放、方向和 App 画面保留的 ADB 验证清单

**Verification:** `maa_debug_replay_gate` and `maa_debug_fault_replays` passed in the Release CTest suite on 2026-08-21. Real-device ADB checks remain intentionally unchecked in [`docs/adb-device-validation-checklist.md`](../../../docs/adb-device-validation-checklist.md).
