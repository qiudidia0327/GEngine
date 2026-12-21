@echo off
setlocal EnableExtensions
chcp 65001 >nul
rem 启动 GEngine MCP HTTP 服务（默认 127.0.0.1:8765/mcp，后台 pythonw）。
rem 可选参数透传，例如：启动MCP服务.bat -Port 8766 -Restart

set "ROOT=%~dp0"
title GEngine MCP HTTP 服务

echo ============================================================
echo   GEngine MCP HTTP 服务（豆包工作 / 自定义连接器）
echo   引擎目录: %ROOT%
echo ============================================================
echo.

powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%scripts\start_mcp_http.ps1" %*
set "RC=%ERRORLEVEL%"

echo.
if "%RC%"=="0" (
    echo [下一步] 豆包工作: 连接器 -^> 新建自定义连接器
    echo          名称: GEngine    传输: HTTP
    echo          URL : http://127.0.0.1:8765/mcp
    echo          请求头留空，保存即可。
) else (
    echo [错误] 启动失败（退出码 %RC%），请看上方信息。
)

echo.
pause
exit /b %RC%
