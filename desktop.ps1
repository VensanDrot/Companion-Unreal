param([switch]$Setup,[switch]$Build,[switch]$Smoke,[switch]$Run,[switch]$Chase,[switch]$TestAvatar,[switch]$LibrarySmoke,[switch]$Talk,[switch]$Friends,[switch]$Menu,[switch]$StudioSmoke,[switch]$VoiceSmoke,[string]$Model,
    [ValidateSet('Before','After')][string]$MotionReview,
    [string]$Sample="$env:USERPROFILE\Documents\Unreal Projects\GameAnimationSample",
    [string]$Engine="$env:USERPROFILE\Epic Games\UE_5.9\Engine")
$ErrorActionPreference="Stop"
Push-Location $PSScriptRoot
try {
$a="apps/Companion.Unreal"
$proj=(Resolve-Path "$a/Companion.uproject").Path
[void][IO.Directory]::CreateDirectory("$PSScriptRoot/artifacts")
if (!(Test-Path "$a/Config/DefaultEngine.ini")) {Copy-Item "$a/Config/DefaultEngine.template" "$a/Config/DefaultEngine.ini"}
if ($VoiceSmoke -and $LibrarySmoke) { throw "Run voice and motion checks separately" }
if ($StudioSmoke -and ($VoiceSmoke -or $LibrarySmoke)) {throw "Run Studio checks separately"}
if ($MotionReview -and ($LibrarySmoke -or $VoiceSmoke -or $StudioSmoke -or $TestAvatar -or $Model)) { throw "Use the saved VRM and run the review separately" }
if ($LibrarySmoke -or $VoiceSmoke -or $StudioSmoke -or $MotionReview) { $Smoke=$true }
if ($Setup) { & "$PSScriptRoot/setup-whisper.ps1" }
if ($Setup -or $Build -or $VoiceSmoke -or $StudioSmoke -or (($Run -or $Talk -or $Friends -or $Menu) -and !(Test-Path 'artifacts/voice/Companion.Core.exe'))) {
    & dotnet build apps/Companion.Core/Companion.Core.csproj -c Release -o artifacts/voice --nologo
    if ($LASTEXITCODE) {throw "Conversation worker build failed"}
}
if ($VoiceSmoke) {
    & dotnet artifacts/voice/Companion.Core.dll --self-test artifacts/voice-tests.txt
    Get-Content artifacts/voice-tests.txt
    if ($LASTEXITCODE) {throw "Conversation provider tests failed"}
}
$collection="local/Mixamo/Collection"
$bank="$a/Saved/DesktopMotions.bytes"
if (Test-Path "$collection/sources.csv") {
    $sources=@(Get-Item "$collection/sources.csv","tools/BakeLibrary.py","tools/IndexMixamo.py")
    $sources+=@(Get-ChildItem -LiteralPath $collection -Recurse -File -Filter *.fbx)
    if (!(Test-Path $bank) -or ($sources | Where-Object LastWriteTimeUtc -gt (Get-Item $bank).LastWriteTimeUtc)) {
        & python -B tools/BakeLibrary.py
        if ($LASTEXITCODE) {throw "Motion bank generation failed"}
    }
}
if (($LibrarySmoke -or $MotionReview) -and !(Test-Path $bank)) {throw "Library smoke requires the local Mixamo bank"}
if ($Setup) {
    if (!(Test-Path "$Sample/Content/Blueprints/SandboxCharacter_CMC.uasset")) {throw "Need the UE 5.9 Game Animation Sample"}
    $ini="$a/Config/DefaultEngine.ini"
    $contents=Get-Content "$Sample/Config/DefaultEngine.ini" -Raw
    foreach ($section in 'Engine.DataDrivenConsoleVariableSettings','PoseSearch.PoseSearchSettings') {
        if (!(Select-String -Path $ini -SimpleMatch "[/Script/$section]" -Quiet)) {
            $m=[regex]::Match($contents,'(?ms)^\[/Script/'+$section+'\].*?(?=^\[|\z)')
            Add-Content $ini ([string][char]10+$m.Value)
        }
    }
    robocopy "$Sample/Content" "$a/Content" /E /XC /XN /XO /R:1 /W:1 /NFL /NDL /NJH /NJS
    if ($LASTEXITCODE -ge 8) {throw "Sample copy failed"}
    foreach ($file in "DefaultGameplayTags.ini","DefaultInput.ini","DefaultNetworkPrediction.ini") {
        if (!(Test-Path "$a/Config/$file")) {Copy-Item "$Sample/Config/$file" "$a/Config/$file"}
    }
}
if ($Build -or $Setup) {
    & "$Engine\Build\BatchFiles\Build.bat" CompanionEditor Win64 Development "-Project=$proj" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=6 *> artifacts/build-desktop.log
    Get-Content artifacts/build-desktop.log -Tail 14
    if ($LASTEXITCODE) {throw "Build failed"}
}
if ($Setup -and !(Test-Path "$a/Saved/AvatarPath.txt")) {
    $env:COMPANION_SAVE="1"
    try { & ./unreal.ps1 -EngineRoot (Split-Path $Engine) -Walk } finally {Remove-Item Env:COMPANION_SAVE}
}
if ($Run -or $Smoke -or $Talk -or $Friends -or $Menu) {
    $log="$PSScriptRoot\artifacts\desktop.log"
    if ($MotionReview) { $log="$PSScriptRoot/artifacts/review-$($MotionReview.ToLowerInvariant()).log" }
    $options='"'+$proj+'" /Engine/Maps/Entry?game=/Script/Companion.DesktopMode -game -DisablePlugins=ModelContextProtocol -windowed -ResX=400 -ResY=400 -nosplash -nosound -NoLiveCoding -unattended -NoScreenMessages -abslog="'+$log+'"'
    if ($Chase -and !$Smoke) {$options+=' -ChaseCursor'}
    if ($Smoke) {$options+=' -CompanionSmoke'}
    if ($MotionReview) {
        $options+=' -MotionReview -NoVSync'
        if ($MotionReview -eq 'After') {$options+=' -FinalReview'}
    }
    if ($LibrarySmoke) {$options+=' -LibrarySmoke'}
    if ($VoiceSmoke) {$options+=' -VoiceSmoke'}
    if ($StudioSmoke) {$options+=' -StudioSmoke'}
    if ($Menu -and $VoiceSmoke -and $Model) {$options+=' -StudioImportTest'}
    if ($Menu -and !$Smoke) {$options+=' -Menu'}
    if ($Talk -and !$Smoke) {$options+=' -Talk'}
    if ($Friends -and !$Smoke) {$options+=' -Friends'}
    if ($TestAvatar -and $Smoke) {$options+=' -TestAvatar'}
    if ($Model) {
        $file=(Get-Item -LiteralPath $Model).FullName
        if ([IO.Path]::GetExtension($file) -notin ".vrm",".glb") {throw "Expected a VRM or GLB"}
        $options+=' -CompanionAvatar="'+$file+'"'
    }
    $p=Start-Process "$Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $options -WindowStyle Hidden -PassThru
    $p.Id
    if ($Smoke) {
        $p.WaitForExit()
        Select-String -Path $log -Pattern 'DESKTOP|Fatal error|: Error:' |Select-Object -Last 14 -ExpandProperty Line
        if ($p.ExitCode -or !(Select-String -Path $log -Pattern 'DESKTOP PASS' -Quiet)) {throw "Smoke test failed"}
        if ($MotionReview) {
            if (!(Select-String -Path $log -Pattern 'DESKTOP PASS REVIEW last=203' -Quiet)) {throw "Review did not complete"}
            & python -B tools/ReviewDesktop.py $MotionReview
            if ($LASTEXITCODE) {throw "Review analysis failed"}
        }
    }
}
} finally {Pop-Location}
