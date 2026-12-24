@echo off
setlocal
pushd "%~dp0" || exit /b 1
where pwsh.exe >nul 2>nul
if errorlevel 1 (
    echo Install PowerShell 7 for Windows x64, then reopen Setup.cmd.
    echo https://learn.microsoft.com/powershell/scripting/install/installing-powershell-on-windows
    goto failed
)
pwsh.exe -NoProfile -STA -File "%~dp0setup.ps1" -Interactive -Verify -Run
if errorlevel 1 goto failed
popd
exit /b 0

:failed
popd
pause
exit /b 1
