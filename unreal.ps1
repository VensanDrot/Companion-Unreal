[CmdletBinding()]
param([string]$EngineRoot = "$env:USERPROFILE\Epic Games\UE_5.9", [switch]$Open, [switch]$Walk)
$ErrorActionPreference='Stop'
$previousWalk=$env:COMPANION_WALK
Push-Location $PSScriptRoot
try {
$editor=Join-Path $EngineRoot 'Engine\Binaries\Win64'
[void][IO.Directory]::CreateDirectory((Join-Path $PSScriptRoot 'artifacts'))
if (!(Test-Path "$editor/UnrealEditor-Cmd.exe")) {throw "Unreal 5.9 missing at $EngineRoot"}
$config='apps/Companion.Unreal/Config'
if (!(Test-Path "$config/DefaultEngine.ini")) {Copy-Item "$config/DefaultEngine.template" "$config/DefaultEngine.ini"}
$proj=(Resolve-Path apps/Companion.Unreal/Companion.uproject).Path
$py=(Resolve-Path tools/UnrealCheck.py).Path
$env:COMPANION_WALK='0'
if ($Walk) {
    python tools/UnrealWalk.py
    if ($LASTEXITCODE -ne 0) {throw "Walk conversion failed"}
    $env:COMPANION_WALK='1'
}
$log=Join-Path (Get-Location) 'artifacts\unreal-check.log'
if ($Open) {
    $cmd = if ($Walk) { " -ExecCmds=`"py $py`" -CompanionPreview" } else { '' }
    Start-Process -FilePath "$editor/UnrealEditor.exe" -ArgumentList "`"$proj`"$cmd"
    return
}
$ed=Join-Path $editor "UnrealEditor-Cmd.exe"
$p=Start-Process -FilePath $ed -ArgumentList "`"$proj`" -run=pythonscript -script=`"$py`" -nullrhi -unattended -nosplash -nosound -nop4 -NoShaderCompile -ini:Engine:[ConsoleVariables]:Editor.AsyncSkinnedAssetCompilation=0 -abslog=`"$log`"" -WindowStyle Hidden -Wait -PassThru
Select-String -Path $log -Pattern 'LogPython: (Error|COMPANION)|: Error:|Fatal error'|Select-Object -First 12 -ExpandProperty Line
if ($p.ExitCode -ne 0 -or !(Select-String -Path $log -SimpleMatch 'COMPANION Pose Search skeleton and channels PASS' -Quiet)) {
    throw "Unreal check failed, see $log"
}
} finally {
    $env:COMPANION_WALK=$previousWalk
    Pop-Location
}
