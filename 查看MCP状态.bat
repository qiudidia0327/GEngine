@echo off
setlocal EnableExtensions
chcp 65001 >nul
rem 查看 GEngine MCP HTTP 健康状态与 logs\mcp_status 状态文件。
title GEngine MCP 状态

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\start_mcp_http.ps1" -Status %*
echo.
pause
exit /b %ERRORLEVEL%
