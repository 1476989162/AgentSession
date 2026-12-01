@echo off
title 停止会话管理器
setlocal

echo.
echo   正在停止会话管理器服务...
echo.

taskkill /f /im sessions.exe >nul 2>&1
if errorlevel 1 (
    echo   没有正在运行的会话管理器进程。
) else (
    echo   服务已停止。
)

echo.
timeout /t 2 >nul
exit /b 0
