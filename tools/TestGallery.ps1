param([switch]$ReviewFixture,
      [ValidatePattern('^[0-9a-fA-F]{8}$')][string[]]$Avatar,
      [string]$Engine)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    . ./tools/SetupPaths.ps1
    $Engine=Find-CompanionEngine $Engine
    $root="apps/Companion.Unreal"
    $project=(Resolve-Path "$root/Companion.uproject").Path
    $selection=Get-FileHash "$root/Saved/AvatarPath.txt"
    $models=@(Get-Content "$root/Saved/Gallery/library.tsv" | ForEach-Object {
        if ($_ -match '^A\t([0-9A-F]{8})\t') { $Matches[1] }
    })
    if (!$Avatar) { $Avatar=$models }
    if (!$Avatar) {throw 'Open Companion once to populate the gallery'}
    foreach ($id in $Avatar) {
        if(!$ReviewFixture -and $id -notin $models){throw "No such saved avatar $id"}
        $log="$PWD/artifacts/rig-$id.log"
        $opts='"'+$project+'" /Engine/Maps/Entry?game=/Script/Companion.DesktopMode -game -DisablePlugins=ModelContextProtocol -windowed -ResX=400 -ResY=400 -nosplash -nosound -NoLiveCoding -unattended -NoScreenMessages -CompanionSmoke -MotionReview -ReviewAvatar='+$id+' -NoVSync -abslog="'+$log+'"'
        if($ReviewFixture) {$opts+=" -ReviewFixture"}
        $p=Start-Process "$Engine/Binaries/Win64/UnrealEditor.exe" -ArgumentList $opts -WindowStyle Hidden -PassThru
        Write-Output "Testing $id in Unreal $($p.Id)"
        $p.WaitForExit()
        Select-String $log -Pattern 'RIG (FAIL|PASS)|Error:|MIXAMO mapped|DESKTOP retarget' | Select-Object -Last 6 -ExpandProperty Line
        if($selection.Hash -ne (Get-FileHash "$root/Saved/AvatarPath.txt").Hash){throw 'Avatar selection changed during review'}
        if($p.ExitCode -or !(Select-String $log -Pattern "RIG PASS avatar=$id complete=204 cuts=204" -Quiet)){throw "Review failed for $id"}
    }
} finally { Pop-Location }
