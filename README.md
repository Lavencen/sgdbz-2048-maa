# 时光大爆炸 2048 Maa Agent

本项目是一个 C++20 Maa Agent，用于接管已经打开的时光大爆炸 2048 页面。Solver 是操作端内部模块，项目内固定构建 `2048-ai`；不启动 App、不登录、不导航，也不在任务结束时退出 App 或返回页面。

## 实现范围

每轮 `2048_SolveStep` 执行以下闭环：

`截图 -> 识别 4x4 等级矩阵 -> Solver -> 棋盘安全区域内滑动 -> 最小等待 -> 连续两次相同矩阵确认稳定`

入口 `2048_Main` 只做一次标题页面门禁。门禁失败或运行配置、模板、算法表、安全区域初始化失败时，不注册自定义动作或立即进入停止路径。`find_best_move == -1` 会记录 `game_over` 并正常停止当前 Maa 任务；不会执行滑动。

当前资源包含等级 1-11 模板。等级 12-15 的运行资源需要补齐后才能识别对应物品；缺模板、歧义、未知等级和低分不会被当作空格。

## 构建

离线 Solver 测试不需要 OpenCV 或 MaaFramework：

```powershell
cmake -S . -B build-solver `
  -DSGDBZ_BUILD_MAA_AGENT=OFF `
  -DSGDBZ_BUILD_VISION=OFF `
  -DSGDBZ_BUILD_TESTS=ON
cmake --build build-solver --config Release
ctest --test-dir build-solver -C Release --output-on-failure
```

识别和运行时测试需要 OpenCV 的 C++ 开发包：

```powershell
cmake -S . -B build `
  -DSGDBZ_BUILD_MAA_AGENT=OFF `
  -DSGDBZ_BUILD_VISION=ON `
  -DSGDBZ_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

构建 Maa Agent 时需要 MaaFramework 发布包，或提供完整、已初始化子模块的 MaaFramework 源码树：

```powershell
cmake -S . -B build-maa `
  -DSGDBZ_BUILD_MAA_AGENT=ON `
  -DSGDBZ_BUILD_VISION=ON `
  -DSGDBZ_BUILD_TESTS=ON `
  -DMAA_FRAMEWORK_SOURCE_DIR=D:/path/to/MaaFramework
cmake --build build-maa --config Release
ctest --test-dir build-maa -C Release --output-on-failure
```

源码树构建会启用 `WITH_REPLAY_CONTROLLER` 和 `WITH_DBG_CONTROLLER`，因此 Ticket 05 的 Debug Controller 回放测试会被注册到 CTest。项目不会修改外部 MaaFramework 源码或回退其已有修改。

需要实机 ADB Controller 时，使用 MaaFramework 源码树构建可额外传入
`-DSGDBZ_MAA_ENABLE_ADB_CONTROLLER=ON`。默认保持关闭，使离线构建不依赖 ADB；已安装的 MaaFramework 包是否包含 ADB Controller 由该包自身决定。

## 离线回放

识别 fixture 使用 `resource/image/2048.jpg`、`2048_1.jpg`、`2048_2.jpg`，Solver fixture 验证 rank 编码、方向映射、非法等级和无合法移动。

构建 Maa Agent 后，下面的命令使用真实 Maa Debug Controller、Maa Resource、Maa Tasker 和 `2048_SolveStep` 自定义动作回放多帧序列：

```powershell
sgdbz_2048_agent.exe --self-test-debug resource debug-replay
```

回放会依次验证页面门禁、一个滑动轮次、两次稳定识别和下一轮 `game_over`。回放帧和 Agent JSONL 日志写入 `debug-replay`；不会连接 ADB，也不会操作真实 App。

内部 `ReplayControllerPort` 仍用于不依赖 Maa 动态库的运行时故障注入测试。

## Maa 接入

Maa 宿主需要：

1. 先让模拟器停留在已经打开且可操作的 2048 页面。
2. 加载 `resource`，启动 `sgdbz_2048_agent` 并传入 Maa Agent identifier。
3. 提交入口任务 `2048_Main`。
4. 让 Pipeline 的 `2048_SolveStep` 自定义动作驱动后续轮次。

Agent 使用 Maa Controller 的截图缓存和滑动 API；任务停止只调用 `MaaTaskerPostStop`，不调用 `StartApp`、`StopApp`、返回键或导航操作。日志由 Maa 原生日志和 `agent-events.jsonl` 组成，后者包含 `run_id`、轮次、矩阵、逐格分数、求解诊断、方向、滑动和终止原因。

## ADB 实机门禁

真实 ADB 验证尚未在本工作区完成。离线 Solver、识别回放、运行时故障注入和 Maa Debug Controller 回放全部通过后，才执行以下检查：

- 实际截图分辨率和宽高比缩放符合配置，且标题门禁只在 2048 页面通过。
- 四个方向的起点、终点和整条线段都落在缩放后的棋盘安全区域。
- 滑动持续时间、最小等待和连续两帧稳定判断符合真实动画节奏。
- 识别失败、滑动失败、求解软超时和稳定性超时停止任务并保存失败截图。
- 无合法移动记录 `game_over`，不被当作脚本错误。
- 停止后 App 和当前页面保持原状，不退出 App、不返回页面。

完整执行步骤和待记录的证据见 [`docs/adb-device-validation-checklist.md`](docs/adb-device-validation-checklist.md)。

## 目录

```text
agent/                 Maa Controller 接缝、运行时、JSONL 日志和 Agent 入口
src/                   BoardState、Solver Adapter、配置、模板目录、识别和页面门禁
third_party/2048-ai/   固定的 2048-ai 源码、CMake 构建和 MIT 许可证
resource/              Pipeline、运行配置、模板和截图 fixture
tests/                 Solver、识别和运行时故障注入测试
docs/                  规格和实现计划
```
