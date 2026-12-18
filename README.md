# GEngine

> **游戏引擎，难点消失**

一款轻量、开源、节点式的游戏引擎：界面像 Godot 一样直观；新手拖蓝图，进阶写 Lua（引擎自带代码编辑器）；内置 AI Agent（可对接任意 OpenAI 兼容模型 / MCP 风格 Bridge）；一键打包独立 Windows 游戏。

- 语言/构建：C++17 + CMake（≥3.20）
- 渲染：OpenGL 3.3 Core（无头模式使用 NullRenderer）
- 编辑器 UI：Dear ImGui（docking）+ Godot 风格深色主题
- 脚本：Lua 5.4（sol2）+ 蓝图可视化（解释执行），二者双向互通
- 物理：Box2D 2.4.1（2D）
- 音频：miniaudio
- AI：Provider 可插拔（OpenAI 兼容 / Anthropic / 本地 mock）+ 127.0.0.1 MCP 风格 Bridge

详细设计见 `docs/` 与 `ARCHITECTURE.md`。

## 快速开始

### 方式一：常规工具链（推荐 VS2022 + CMake ≥ 3.20）

```powershell
# 隔离构建目录（不污染用户 build/）
cmake -B build_agent -S . -DCMAKE_BUILD_TYPE=Debug -DGE_AGENT_MODE=ON
cmake --build build_agent --config Debug --parallel 2

# 一条命令跑全部无头测试（Job Object 隔离、超时自杀）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1 -SkipBuild
```

### 方式二：仓库内便携工具链（无 VS2022 / 无管理员权限）

若系统未安装 CMake/编译器，可把便携版工具链放到仓库内 `.toolchain/`（已被 `.gitignore` 忽略，不会入库、不改系统 PATH/注册表）：

```
.toolchain/
├─ cmake/bin/cmake.exe            # 便携 CMake（PyPI cmake wheel 解包）
└─ mingw64/bin/g++.exe ...        # 便携 MinGW-w64（MSYS2 包解包）
```

`scripts/run_tests_isolated.ps1` 与 `scripts/dev_build.ps1` 会自动探测并仅在**当前进程内**注入 PATH。
布局约定详见 `docs/toolchain.md`。

### 人工查看编辑器（仅用户自行启动，AI 不得启动 GUI）

```powershell
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
.\build\bin\GEEditor.exe
```

## 命令行开关（GEEditor / GERuntime）

| 开关 | 说明 |
|---|---|
| `--headless` | 无头模式：不建窗口、不初始化 GL/音频、不读真实键鼠 |
| `--run-tests [filter]` | 运行已注册测试并退出（退出码 0 = 全过） |
| `--smoke` | 无头自检：初始化模块 → 加载示例工程 → 跑 60 帧 → 退出 |
| `--benchmark` | 运行性能基准并输出 JSON 到 `logs/benchmark.json` |
| `--project <dir>` | 指定工程目录（`.geproj` 所在目录） |
| `--scene <file>` | 指定启动场景 `.gescene` |
| `--agent` | agent 模式（关闭热重载/弹窗，日志写 `logs/agent_<pid>.log`） |
| `--frames <n>` | 无头运行帧数上限（测试/基准用） |

## 测试与验证（唯一允许的自动化入口）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1
```

- 构建目录固定 `build_agent/`；
- Job Object 限额（1GB 内存 / 120s CPU / KILL_ON_JOB_CLOSE），整体 180s 超时；
- 日志写入 `logs/test_agent.log`，失败返回非零退出码。

## 工程结构

见 `ARCHITECTURE.md` 与方案第 3 节。

## 许可证

第三方依赖许可证见 `third_party/README.md`。本项目源码采用 MIT 许可证。
