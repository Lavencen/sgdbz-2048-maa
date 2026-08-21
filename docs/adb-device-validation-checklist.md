# ADB 实机验证清单

本清单是 Ticket 05 的设备门禁，不是已完成的设备测试记录。当前工作区只完成了
离线 CTest 和 Maa Debug Controller 回放；不得把下面的未勾选项当作实机验收结果。

## 构建前置条件

- [ ] 使用含 ADB Controller 的 MaaFramework 包，或以源码树配置
  `-DSGDBZ_MAA_ENABLE_ADB_CONTROLLER=ON` 后构建 Agent。
- [ ] `adb devices` 只显示本次验证目标，且 Maa Controller 可以完成一次截图。
- [ ] 模拟器或设备已经停在可操作的 2048 页面；本 Agent 不启动 App、不登录、不导航。
- [ ] 保留本次运行的 `agent-events.jsonl`、Maa 原生日志和 `failures/` 目录。

示例源码树配置：

```powershell
cmake -S . -B build-maa-adb `
  -DSGDBZ_BUILD_MAA_AGENT=ON `
  -DSGDBZ_BUILD_VISION=ON `
  -DSGDBZ_BUILD_TESTS=ON `
  -DSGDBZ_MAA_ENABLE_ADB_CONTROLLER=ON `
  -DMAA_FRAMEWORK_SOURCE_DIR=D:/path/to/MaaFramework
cmake --build build-maa-adb --config Release
ctest --test-dir build-maa-adb -C Release --output-on-failure
```

## 页面与缩放

- [ ] 在正确 2048 页面提交 `2048_Main`，记录首个 `screen_gate` 事件及截图宽高。
- [ ] 用非 2048 页面重复入口，确认立即得到 `screen_gate_failed`，没有 `swipe` 事件，且保留失败截图。
- [ ] 以 `resource/config/2048.json` 的 `1080x2400` 为基准，确认实际宽高比在配置的 2% 容差内。
- [ ] 从日志或复核脚本确认四个方向的起点、终点和整个线段都在按实际分辨率缩放后的 `swipe_safe_area` 内。

## 操作闭环

- [ ] 观察至少一轮 `screenshot -> recognition -> solver -> swipe -> stability`，并保存对应的同一 `run_id` 与 `cycle`。
- [ ] 核对 JSONL 的 16 格矩阵、逐格等级/空位证据、分数、Solver 诊断、方向、滑动坐标和时长。
- [ ] 确认滑动后先满足 `min_settle_wait_ms`，再有两条相同矩阵的 `stability_sample`，最后出现 `stable:true`。
- [ ] 在实际动画节奏下确认不会读取动画中间态并进入下一轮。

## 终止与页面保留

- [ ] 在识别失败、滑动失败、Solver 超时和稳定性超时场景中，确认任务停止、JSONL 写出终止原因，并在可获取截图时保存失败帧。
- [ ] 进入无合法移动状态，确认 `game_over`、零次后续滑动和正常任务停止。
- [ ] 每种停止后确认 App 仍在前台、当前 2048 页面未被退出或返回；没有 `StartApp`、`StopApp`、返回键或导航操作。
- [ ] 归档实际设备分辨率、日期、Agent 版本、日志路径和失败截图路径；不要把 ADB serial 写入 Agent JSONL。
