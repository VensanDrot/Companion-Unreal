param(
    [switch]$Rig, [switch]$Build, [switch]$Test, [switch]$Run,
    [ValidateRange(0,7680)][int]$Width=0,
    [string]$Engine
)
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    . ./tools/SetupPaths.ps1
    $Engine=Find-CompanionEngine $Engine
    $proj=(Resolve-Path apps/Companion.Unreal/Companion.uproject).Path
    [void][IO.Directory]::CreateDirectory("$PSScriptRoot/artifacts")
    if ($Build) { & ./desktop.ps1 -Build -Engine $Engine }
    if ($Rig) {
        $py=(Resolve-Path tools/BuildRetarget.py).Path
        $log="$PWD/artifacts/rig.log"
        $opts=@(
            ('"{0}"' -f $proj), '-run=pythonscript', ('-script="{0}"' -f $py),
            '-nullrhi -unattended -nosplash -nosound -nop4 -NoShaderCompile',
            '-ini:Engine:[ConsoleVariables]:Editor.AsyncSkinnedAssetCompilation=0',
            ('-abslog="{0}"' -f $log)
        )
        $p=Start-Process "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe" -ArgumentList $opts -Wait -PassThru -WindowStyle Hidden
        Select-String -Path $log -Pattern 'LogPython: (Error|LAB ready)' | Select-Object -ExpandProperty Line
        if ($p.ExitCode -or !(Select-String -Path $log -Pattern 'LAB ready' -Quiet)) {
            throw "Failed to create rigs. See $log"
        }
    }
    if ($Run -or $Test) {
        # Request a physical pixel size. Keep room for window borders and the taskbar.
        if (!$Width) {
            $display=Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue |
                Where-Object { $_.CurrentHorizontalResolution -and $_.CurrentVerticalResolution } |
                Sort-Object CurrentHorizontalResolution -Descending | Select-Object -First 1
            $Width=1440
            if ($display) {
                $Width=16*[Math]::Floor([Math]::Min(3600,[Math]::Min(
                    $display.CurrentHorizontalResolution*.86,$display.CurrentVerticalResolution*1.28))/16)
            }
        }
        if ($Width -lt 640) { throw "Use at least 640 pixels for the lab width." }
        $Height=[int]($Width*0.625)
        $log=if ($Test) {"$PWD/artifacts/lab-smoke.log"} else {"$PWD/artifacts/lab.log"}
        $opts=@(
            ('"{0}"' -f $proj), '/Engine/Maps/Entry?game=/Script/Companion.LabMode',
            "-game -DisablePlugins=ModelContextProtocol -windowed -ResX=$Width -ResY=$Height -nosplash -nosound -NoLiveCoding",
            '-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDPIInGameMode=True,[/Script/Engine.UserInterfaceSettings]:bAllowHighDpiWhenUnattended=True',
            '-unattended -NoScreenMessages', ('-abslog="{0}"' -f $log)
        )
        $style='Normal'
        if ($Test) {
            $opts+='-LabTest'
            $style='Hidden'
        }
        $p=Start-Process "$Engine/Binaries/Win64/UnrealEditor.exe" -ArgumentList $opts -PassThru -WindowStyle $style
        $p.Id
        if ($Test) {
            $p.WaitForExit()
            Select-String -Path $log -Pattern 'LAB |IKRig.*Warning|: Error:' | Select-Object -ExpandProperty Line
            if ($p.ExitCode -or !(Select-String -Path $log -Pattern 'LAB PASS' -Quiet)) {
                throw "Lab test failed. See $log"
            }
        }
    }
} finally {
    Pop-Location
}
