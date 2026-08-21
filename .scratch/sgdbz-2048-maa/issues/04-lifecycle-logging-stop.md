# 04 — 任务生命周期、日志与终止语义

**What to build:** Agent 在资源无效时启动硬失败，在任务运行时保持单任务串行，并把每轮识别、求解、滑动、稳定性和终止原因写入可追踪的结构化日志；游戏结束与脚本错误有不同语义。

**Blocked by:** 03 — 单轮 Maa 操作闭环

**Status:** completed

- [x] 配置、模板、算法表和安全区域启动校验失败时不注册自定义动作
- [x] 同一 Agent 运行期间第二个任务请求被拒绝并记录 `busy`
- [x] 每次任务生成 `run_id`，每轮带递增 `cycle`
- [x] Agent JSONL 记录截图尺寸、矩阵、逐格证据、Solver 诊断、方向、滑动和稳定结果
- [x] Maa 原生日志与 Agent JSONL 同时启用，关键终止事件立即 flush
- [x] 求解软超时丢弃方向并停止，不执行滑动
- [x] `has_move=false` 记录 `game_over` 并正常停止；其他错误进入失败停止路径
- [x] 错误时保留失败截图，正常结束时不停止 App、不返回页面

**Verification:** `runtime_tests` and `maa_debug_fault_replays` passed in the Release CTest suite on 2026-08-21.
