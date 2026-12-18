# CHANGELOG

本项目遵循语义化版本（`v0.1.0` 起），提交遵循 Conventional Commits（`type(scope): 描述`）。

## [v0.1.0] - 2026-12-18

### Added
- 阶段1 底层基座：SDL2 静态版本、Window/Input（按下/保持/抬起三态）/Time（固定步长 1/50 + time scale）/Random(PCG32)/Math(Vec2/3/4、Mat4、Quat)/EventBus/Logger（控制台+文件、10MB×5 滚动、200 行崩溃环形缓冲）
- 阶段1 集成：`Application` 主循环（`IModule` 生命周期、窗口 ESC 退出、`--fixed-dt` 无头确定性步进、NullRenderer/GLRenderer）
- 阶段2 无头模式与测试隔离：`--headless` `--agent` `--run-tests [filter]` `--smoke` `--frames` `--test-timeout` `--crash-test`；日志按进程隔离 `logs/agent_<pid>.log`；`scripts/run_tests_isolated.ps1`（Job Object 1GB/120s/KILL_ON_JOB_CLOSE + 隐藏窗口 + Idle 优先级 + 180s 超时）；`.qoder/rules.md` 隔离红线
- 2.1 错误码与崩溃转储：`ge::ErrorCode` 分段枚举 + `docs/error_codes.md`；Windows `SetUnhandledExceptionFilter` + `MiniDumpWriteDump` → `logs/crash_<时间>.dmp/.log`（含最后 200 条日志，退出码镜像异常码 0xC0000005）；headless/agent 不弹框
- 2.2 测试金字塔骨架：自研 `GE_TEST`（每用例超时看门狗 30s、`[PASS]/[FAIL]/[SUMMARY]`、失败非零退出码 124=超时）；26 个单元/集成测试全绿（含真实子进程崩溃转储验证）；`--smoke` 60 帧自检
- 便携工具链支持（`.toolchain/`，仅进程内 PATH）：CMake 3.31.6 + MinGW-w64 GCC 16.2 + Ninja；`GE_DEPS_CACHE_DIR` 本地依赖缓存（离线/慢网可用）
- 文档：`docs/toolchain.md`、`docs/coding_style.md`、`third_party/README.md`

## [Unreleased]

### Added
- 1.1 CMake 骨架与目录结构（`ge_core` / `GEEditor`）、`cmake/Dependencies.cmake`
- 1.9 Git 仓库初始化、`.gitignore`、`.qoder/rules.md`、提交与 tag 规范
- 文档骨架：README / ROADMAP / ARCHITECTURE / CHANGELOG / docs/error_codes.md
- 脚本：`scripts/run_tests_isolated.ps1`、`scripts/dev_build.ps1`、`scripts/gen_lua_docs.py`（占位）
- 便携工具链探测（`.toolchain/`，仅进程内 PATH，不改系统）
