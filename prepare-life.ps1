# Generate local enhanced assets and their rig for a self-contained VRM.
param(
    [Parameter(Mandatory=$true)][string]$Model,
    [switch]$Reuse,
    [string]$Engine
)
$ErrorActionPreference = 'Stop'
$file = Get-Item -LiteralPath $Model
if ($file.Extension -ne '.vrm' -or $file.Length -gt 200MB) { throw 'Choose an embedded VRM file under 200 MB.' }
$key = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
Push-Location $PSScriptRoot
try {
    $app = "$PSScriptRoot/apps/Companion.Unreal"
    $saved = "$app/Saved"
    . ./tools/SetupPaths.ps1
    [void][IO.Directory]::CreateDirectory($saved)
    [void][IO.Directory]::CreateDirectory("$PSScriptRoot/artifacts")
    $log = "$PSScriptRoot/artifacts/life.log"
    if (!$Reuse) {
        $Engine=Find-CompanionEngine $Engine
        [IO.File]::WriteAllText("$saved/LifeRequest.txt",$file.FullName)
        $py = (Resolve-Path tools/PrepareLife.py).Path
        $opts = @(
            ('"{0}/Companion.uproject"' -f $app), '-run=pythonscript', ('-script="{0}"' -f $py),
            '-AllowCommandletRendering -DisablePlugins=ModelContextProtocol -unattended -nosplash -nosound -nop4',
            '-ini:Engine:[ConsoleVariables]:Editor.AsyncSkinnedAssetCompilation=0',
            ('-abslog="{0}"' -f $log)
        )
        $p = Start-Process "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe" -ArgumentList $opts -Wait -WindowStyle Hidden -PassThru
        if ($p.ExitCode -or !(Select-String -Path $log -Pattern 'LIFE toon ready' -Quiet)) {
            throw "Avatar preparation failed. See $log"
        }
    }
    # AutoVrm chooses a cache version by skeleton. Use its actual result,
    # including armature-v2 rigs, rather than guessing the version in PowerShell.
    $marker=if($Reuse){"$saved/Model_$key.txt"}else{"$saved/LifeMesh.txt"}
    $mesh=[IO.File]::ReadAllText($marker).Trim()
    if($mesh -cnotmatch '^/Game/Private/Life/V([a-f0-9]{16})/'){throw 'Missing generated VRM mesh.'}
    $id=$Matches[1]
    $profile="V$id"
    $rig = [IO.File]::ReadAllText("$saved/Rig_$id.txt").Trim()
    if (!$mesh.StartsWith("/Game/Private/Life/$profile/") -or !$rig.StartsWith('/Game/Private/Retarget/')) {
        throw 'The prepared mesh or rig does not match this request.'
    }
    foreach ($path in @($mesh,$rig)) {
        $relative = $path.Split('.')[0].Substring(6)
        if (!(Test-Path -LiteralPath "$app/Content/$relative.uasset")) {throw "Missing $relative"}
    }
    if (!(Test-Path "$saved/Motion_$id.txt")) {throw 'Missing spring profile'}
    $files = @{'AvatarPath'=$mesh; 'RetargetPath'=$rig; "Model_$key"=$mesh}
    foreach ($item in $files.Keys) {
        if ((Test-Path "$saved/$item.txt") -and !(Test-Path "$saved/$item.preLife")) {
            Copy-Item "$saved/$item.txt" "$saved/$item.preLife"
        }
        [IO.File]::WriteAllText("$saved/$item.txt",$files[$item])
    }
    if(!(Test-Path -LiteralPath "$saved/Model_$key.label")){
        [IO.File]::WriteAllText("$saved/Model_$key.label",$file.BaseName)
    }
    Write-Output "Selected $mesh"
} finally { Pop-Location }
