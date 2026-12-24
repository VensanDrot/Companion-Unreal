@echo off
setlocal
if not exist "%~dp0apps\Companion.Unreal\Binaries\Win64\UnrealEditor-Companion.dll" goto setup
if not exist "%~dp0apps\Companion.Unreal\Saved\AvatarPath.txt" goto setup
if not exist "%~dp0apps\Companion.Unreal\Saved\DesktopMotions.bytes" goto setup
if not exist "%~dp0apps\Companion.Unreal\Saved\HandMotion.bytes" goto setup
pwsh.exe -NoProfile -File "%~dp0desktop.ps1" -Menu
if errorlevel 1 (
    pause
    exit /b 1
)
exit /b 0
:setup
call "%~dp0Setup.cmd"
exit /b %errorlevel%
