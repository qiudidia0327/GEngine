# CHANGELOG

本项目遵循语义化版本（`v0.1.0` 起），提交遵循 Conventional Commits（`type(scope): 描述`）。

## [Unreleased]

### Added
- 1.1 CMake 骨架与目录结构（`ge_core` / `GEEditor`）、`cmake/Dependencies.cmake`
- 1.9 Git 仓库初始化、`.gitignore`、`.qoder/rules.md`、提交与 tag 规范
- 文档骨架：README / ROADMAP / ARCHITECTURE / CHANGELOG / docs/error_codes.md
- 脚本：`scripts/run_tests_isolated.ps1`、`scripts/dev_build.ps1`、`scripts/gen_lua_docs.py`（占位）
- 便携工具链探测（`.toolchain/`，仅进程内 PATH，不改系统）
