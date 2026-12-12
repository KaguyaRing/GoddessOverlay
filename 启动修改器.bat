@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 即将注入游戏内修改器，请在 UAC 窗口点“是”。
GoddessInjector.exe
echo.
pause
