@echo off
title 会话管理器
setlocal enabledelayedexpansion

set "DIR=%~dp0"
set "EXE=%DIR%build\sessions.exe"
set "PORT=8321"
set "URL=http://127.0.0.1:%PORT%"

if not exist "%EXE%" (
    echo.
    echo   [错误] 找不到程序文件
    echo   %EXE%
    echo.
    echo   请确认 build\sessions.exe 存在。
    echo.
    pause
    exit /b 1
)

echo.
echo   ==========================================
echo              会 话 管 理 器
echo   ==========================================
echo.

echo   正在启动服务（若已在运行会自动跳过）...
start "" /min "%EXE%" --port %PORT%

set /a tries=0
:waitloop
set /a tries+=1
if !tries! GTR 60 goto timeout
rem 用 PowerShell 探测端口，比 curl 的 errorlevel 更可靠
powershell -NoProfile -Command "try{(Invoke-WebRequest -Uri '%URL%/api/stats' -TimeoutSec 2 -UseBasicParsing).StatusCode}catch{exit 1}" >nul 2>&1
if not errorlevel 1 goto ready
ping -n 1 -w 250 127.0.0.1 >nul
goto waitloop

:ready
echo   服务已就绪，正在打开浏览器...
echo.
echo   地址: %URL%
echo.
echo   提示: 关闭本窗口不会停止服务
echo         停止服务请运行 停止服务.bat
echo.
start "" "%URL%"
exit /b 0

:timeout
echo.
echo   [超时] 服务未能启动，端口 %PORT% 可能被占用。
echo.
echo   请手动运行下面命令查看具体报错:
echo     build\sessions.exe --port %PORT%
echo.
pause
exit /b 1
