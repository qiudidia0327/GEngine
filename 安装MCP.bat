@echo off
setlocal EnableExtensions
chcp 65001 >nul
rem GEngine MCP 一键安装（STDIO 统一接入；默认 auto）。
rem 双击运行出现菜单；带参数运行时直接透传给 scripts\install_mcp.ps1。

set "ROOT=%~dp0"
set "PS1=%ROOT%scripts\install_mcp.ps1"
title GEngine MCP 安装

echo ============================================================
echo   GEngine MCP 客户端安装（STDIO：python + ge_mcp.py）
echo   引擎目录: %ROOT%
echo ============================================================
echo.

if not exist "%PS1%" (
    echo [错误] 找不到 scripts\install_mcp.ps1，请确认本 bat 位于引擎根目录。
    echo.
    pause
    exit /b 1
)

rem 高级用法：带参数运行时直接透传，例如 安装MCP.bat -Client cursor -DryRun
if not "%~1"=="" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%PS1%" %*
    pause
    exit /b %ERRORLEVEL%
)

set "PY="
if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
if not defined PY if exist "%LOCALAPPDATA%\Programs\Python\Python313\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python313\python.exe"
if not defined PY if exist "%LOCALAPPDATA%\Programs\Python\Python311\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python311\python.exe"
if not defined PY if exist "%LOCALAPPDATA%\Programs\Python\Python310\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python310\python.exe"
if not defined PY (
    for /f "delims=" %%P in ('where python 2^>nul') do if not defined PY set "PY=%%P"
)
if not defined PY (
    for /f "delims=" %%P in ('where py 2^>nul') do if not defined PY set "PY=%%P"
)
if not defined PY if exist "%ROOT%python\python.exe" set "PY=%ROOT%python\python.exe"

if not defined PY (
    echo [错误] 未找到 Python 3.8+。
    echo        请从 https://www.python.org/downloads/ 安装并勾选 Add python.exe to PATH，
    echo        然后重新运行本 bat。
    echo.
    pause
    exit /b 1
)

echo [bat] 使用 Python: %PY%
echo.
echo   1. 默认 auto（工程 .mcp.json + 已检测到的客户端）
echo   2. 全部客户端 all（Claude Desktop / Cursor / Windsurf / VS Code 等）
echo   3. 仅工程 .mcp.json（豆包 / Qoder / Trae / WorkBuddy / Claude Code）
echo   4. 列出支持的客户端（-ListClients）
echo   5. 退出
echo.
set "CHOICE=1"
set /p "CHOICE=请选择 [1]: "

set "ARGS=-Client auto -SmokeTest"
if "%CHOICE%"=="2" set "ARGS=-Client all -SmokeTest"
if "%CHOICE%"=="3" set "ARGS=-Client doubao -SmokeTest"
if "%CHOICE%"=="4" set "ARGS=-ListClients"
if "%CHOICE%"=="5" exit /b 0

echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%PS1%" -PythonExe "%PY%" %ARGS%
set "RC=%ERRORLEVEL%"

echo.
if not "%RC%"=="0" (
    echo [错误] 安装或冒烟测试失败（退出码 %RC%），请看上方红色 [mcp] 信息。
    echo        排查见 docs\MCP使用手册.md 或 tools\mcp\README.md。
    echo.
    pause
    exit /b %RC%
)

echo [完成] 已写入 MCP 配置，请重启 AI 客户端并启用 ge-engine 服务。
echo.
pause
exit /b 0
