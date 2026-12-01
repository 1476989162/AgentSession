@echo off
title AgentSession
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
    echo   请先编译：cmake --build build
    echo.
    pause
    exit /b 1
)

rem ---------------------------------------------------------------
rem  启动参数：双击时无参数 -> 显示菜单
rem            start.bat web  -> 直接开网页版
rem            start.bat tui  -> 直接开终端版
rem ---------------------------------------------------------------
set "MODE=%~1"
if /i "%MODE%"=="web" goto run_web
if /i "%MODE%"=="tui" goto run_tui

:menu
cls
echo.
echo   ==========================================
echo              A g e n t S e s s i o n
echo   ==========================================
echo.
echo     检索本机所有 AI Agent 的会话记录
echo.
echo     [1]  网页版    浏览器界面，排版完整
echo     [2]  终端版    不弹窗口，纯键盘操作
echo.
echo     [Q]  退出
echo.
set "CHOICE="
set /p "CHOICE=  请选择 (1/2/Q): "

rem 去掉可能的前后空格
for /f "tokens=* delims= " %%A in ("!CHOICE!") do set "CHOICE=%%A"

if /i "!CHOICE!"=="1" goto run_web
if /i "!CHOICE!"=="2" goto run_tui
if /i "!CHOICE!"=="q" goto quit
if /i "!CHOICE!"=="quit" goto quit
if /i "!CHOICE!"=="exit" goto quit

rem 空输入或无法识别 -> 回到菜单重新选择
echo.
echo   [提示] 请输入 1 或 2，或按 Q 退出。
timeout /t 2 >nul
goto menu

:quit
echo.
echo   已退出。
timeout /t 1 >nul
exit /b 0

rem ---------------------------------------------------------------
rem  网页版：后台启动服务 + 等端口就绪 + 打开浏览器
rem ---------------------------------------------------------------
:run_web
echo.
echo   正在启动网页版服务...
echo.

rem ---- 已在运行则直接打开浏览器 ----
curl -s -m 2 -o nul "%URL%/api/stats" 2>nul
if not errorlevel 1 (
    echo   服务已在运行，直接打开页面。
    start "" "%URL%"
    exit /b 0
)

rem ---- 后台启动服务（脱离当前进程树）----
powershell -NoProfile -Command "Start-Process -FilePath '%EXE%' -ArgumentList '--port','%PORT%' -WindowStyle Hidden" >nul 2>&1

rem ---- 等待端口就绪：最多等 30 秒 ----
set /a tries=0
:waitloop
set /a tries+=1
if !tries! GTR 120 goto timeout
curl -s -m 2 -o nul "%URL%/api/stats" 2>nul
if not errorlevel 1 goto web_ready
ping -n 1 -w 250 127.0.0.1 >nul
goto waitloop

:web_ready
echo   服务已就绪，正在打开浏览器...
echo.
echo   地址: %URL%
echo.
echo   提示: 关闭本窗口不会停止服务
echo         停止服务请运行 停止服务.bat
echo.
start "" "%URL%"
exit /b 0

rem ---------------------------------------------------------------
:run_tui
echo.
echo   正在进入终端界面...
echo   提示: q 退出, Tab 切换焦点, Ctrl+R 重建索引
echo.
timeout /t 1 >nul
"%EXE%" --tui
rem TUI 退出后：带参数调用则直接结束，双击则回到菜单
if /i "%MODE%"=="tui" exit /b 0
goto menu

:timeout
echo.
echo   [超时] 服务未能启动，端口 %PORT% 可能被占用。
echo.
echo   请手动运行以下命令查看具体报错:
echo     build\sessions.exe --port %PORT%
echo.
pause
exit /b 1
