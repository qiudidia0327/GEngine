@echo off
setlocal EnableExtensions
chcp 65001 >nul
rem 停止 GEngine MCP HTTP 服务（默认端口 8765，或透传 -Port N）。
title 停止 GEngine MCP 服务

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\start_mcp_http.ps1" -Stop %*
echo.
pause
exit /b %ERRORLEVEL%
