#requires -Version 7.2
[CmdletBinding()]
param(
    [string]$Engine, [string]$Sample, [string]$Pack, [string]$Model,
    [switch]$CheckOnly, [switch]$SkipWhisper, [switch]$Verify, [switch]$Run, [switch]$Interactive
)
$ErrorActionPreference='Stop'
if(!$IsWindows -or ![Environment]::Is64BitProcess){throw 'Use 64-bit PowerShell 7 on Windows.'}
. "$PSScriptRoot/tools/SetupPaths.ps1"
$app="$PSScriptRoot/apps/Companion.Unreal"
$saved="$app/Saved"
$transfer="$PSScriptRoot/tools/MotionPack.ps1"
function Select-SetupFile([string]$Title, [string]$Filter) {
    Add-Type -AssemblyName System.Windows.Forms
    $picker=[Windows.Forms.OpenFileDialog]::new()
    try {
        $picker.Title=$Title
        $picker.Filter=$Filter
        $picker.RestoreDirectory=$true
        if($picker.ShowDialog() -ne 'OK'){throw 'Setup cancelled.'}
        return $picker.FileName
    } finally {$picker.Dispose()}
}

# Run all prerequisite checks before touching the project.
$issues=[Collections.Generic.List[string]]::new()
try {$Engine=Find-CompanionEngine $Engine} catch {$issues.Add($_.Exception.Message)}
try {$Sample=Find-CompanionSample $Sample} catch {$issues.Add($_.Exception.Message)}
if(!(Get-Command dotnet.exe -ErrorAction SilentlyContinue) -or !(dotnet --list-sdks | Where-Object {$_ -match '^10\.'})){
    $issues.Add('Install the .NET 10 x64 SDK. https://dotnet.microsoft.com/download/dotnet/10.0')
}
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
if(!(Test-Path -LiteralPath $vswhere) -or !(& $vswhere -products '*' -version '[17.0,)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)){
    $issues.Add('Install VS 2022 or Build Tools with MSVC x64/x86, Windows SDK and .NET Framework 4.8 SDK.')
}
$kits=(Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue).KitsRoot10
if(!$kits -or !(Test-Path "$kits/Include/10.*/um/Windows.h")){
    $issues.Add('Install Windows SDK 10.0.26100 through Visual Studio Installer.')
}
$fx=Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Microsoft SDKs\NETFXSDK\4.8*' -ErrorAction SilentlyContinue
if(!($fx | Where-Object {Test-Path -LiteralPath "$($_.KitsInstallationFolder)/Include/um/mscoree.h"})){
    $issues.Add('Add the .NET Framework 4.8 SDK through Visual Studio Installer.')
}
if(!$SkipWhisper -and !(Get-Command curl.exe -ErrorAction SilentlyContinue)){
    $issues.Add('Install curl for the local Whisper download or pass -SkipWhisper.')
}
if(!$Pack){
    $Pack=@("$PSScriptRoot/local/Companion-Transfer.zip","$PSScriptRoot/Companion-Transfer.zip") |
        Where-Object {Test-Path -LiteralPath $_ -PathType Leaf} | Select-Object -First 1
}
$packedModel=$false
if($Interactive -and !$CheckOnly -and !$issues.Count -and !$Pack -and !(& $transfer -Installed)){
    $Pack=Select-SetupFile 'Choose your private Companion transfer pack' 'Transfer pack (*.zip)|*.zip'
}
if($Pack){
    try {
        $Pack=(Get-Item -LiteralPath $Pack).FullName
        $packedModel=(& $transfer -Pack $Pack -VerifyOnly).HasAvatar
    } catch {$issues.Add("Transfer pack failed validation. $($_.Exception.Message)")}
} elseif(!(& $transfer -Installed)){
    $issues.Add('Copy your private Companion-Transfer.zip to the repo root or pass -Pack. On the source PC, run ./tools/MotionPack.ps1 -Export.')
}

function Test-ActiveAsset([string]$Marker) {
    $path="$saved/$Marker.txt"
    if(!(Test-Path -LiteralPath $path -PathType Leaf)){return $false}
    $asset=[IO.File]::ReadAllText($path).Trim()
    if($asset -notmatch '^/Game/([\w/-]+)\.\w+$'){return $false}
    return (Test-Path -LiteralPath "$app/Content/$($Matches[1]).uasset" -PathType Leaf)
}
function Test-ActiveCharacter {
    if(!(Test-ActiveAsset 'AvatarPath')){return $false}
    $path=[IO.File]::ReadAllText("$saved/AvatarPath.txt").Trim()
    if($path -match '^/Game/Private/Life/V([0-9a-f]{16})/'){
        $id=$Matches[1]
        return ((Test-ActiveAsset "Rig_$id") -and (Test-Path -LiteralPath "$saved/Motion_$id.txt"))
    }
    # GLBs and the legacy preview can use the limb-direction fallback.
    return $true
}
$usePackedModel=$false
if(!$Model -and !(Test-ActiveCharacter)){
    $localModel="$PSScriptRoot/local/Avatar.vrm"
    if(Test-Path -LiteralPath $localModel -PathType Leaf){$Model=$localModel}
    elseif($packedModel){$usePackedModel=$true}
    elseif($Interactive -and !$CheckOnly -and !$issues.Count){$Model=Select-SetupFile 'Choose your first character' 'VRM avatar (*.vrm)|*.vrm'}
    else{$issues.Add('Provide your first avatar with -Model "C:\Models\Avatar.vrm", local/Avatar.vrm or a pack containing it.')}
}
if($Model){
    try {
        $file=Get-Item -LiteralPath $Model
        if($file.PSIsContainer -or $file.Extension -ne '.vrm' -or $file.Length -lt 28 -or $file.Length -gt 200MB){throw 'Expected a self-contained VRM of up to 200 MB.'}
        $Model=$file.FullName
    } catch {$issues.Add($_.Exception.Message)}
}
if($issues.Count){throw ("Setup needs the following items" + [Environment]::NewLine + ($issues -join [Environment]::NewLine))}
Write-Host "Unreal 5.9  $Engine"
Write-Host "Epic sample  $Sample"
Write-Host 'Verified the 204 animation clips and four hand tracks.'
if($CheckOnly){return}

Push-Location $PSScriptRoot
try {
    $project=(Resolve-Path -LiteralPath "$app/Companion.uproject").Path.Replace('\','/')
    $running=Get-CimInstance Win32_Process -Filter "Name='UnrealEditor.exe' OR Name='UnrealEditor-Cmd.exe'" |
        Where-Object {$_.CommandLine -and $_.CommandLine.Replace('\','/').Contains($project,[StringComparison]::OrdinalIgnoreCase)}
    if($running){throw 'Exit Companion and close this project in the editor before rebuilding.'}

    if($Pack){$null=& $transfer -Pack $Pack -SkipAvatar:(!$usePackedModel)}
    if($usePackedModel){$Model=$localModel}
    Write-Host 'Restoring missing Epic content and motion-matching settings...'
    $ini="$app/Config/DefaultEngine.ini"
    if(!(Test-Path -LiteralPath $ini)){Copy-Item -LiteralPath "$app/Config/DefaultEngine.template" -Destination $ini}
    $contents=Get-Content -LiteralPath "$Sample/Config/DefaultEngine.ini" -Raw
    foreach($section in 'Engine.DataDrivenConsoleVariableSettings','PoseSearch.PoseSearchSettings'){
        $key="[/Script/$section]"
        if(!(Select-String -LiteralPath $ini -SimpleMatch $key -Quiet)){
            $m=[regex]::Match($contents,'(?ms)^'+[regex]::Escape($key)+'.*?(?=^\[|\z)')
            if(!$m.Success){throw "Missing sample config section $key"}
            Add-Content -LiteralPath $ini -Value ([string][char]10+$m.Value)
        }
    }
    foreach($file in 'DefaultGameplayTags.ini','DefaultInput.ini','DefaultNetworkPrediction.ini'){
        if(!(Test-Path -LiteralPath "$app/Config/$file")){Copy-Item -LiteralPath "$Sample/Config/$file" -Destination "$app/Config/$file"}
    }
    # Missing files only. Never mirror, prune or overwrite generated user content.
    $PSNativeCommandUseErrorActionPreference=$false # Robocopy uses exit codes 1-7 for success too.
    robocopy "$Sample/Content" "$app/Content" /E /XC /XN /XO /R:1 /W:1 /NFL /NDL /NJH /NJS /XJ /NP /XD "$Sample/Content/Private"
    if($LASTEXITCODE -ge 8){throw "Epic content copy failed ($LASTEXITCODE). Check disk space and rerun setup."}
    if(!$SkipWhisper){& ./setup-whisper.ps1}
    Write-Host 'Building the desktop application and conversation worker...'
    & ./desktop.ps1 -Engine $Engine -Build
    if(!(& $transfer -Installed)){throw 'Motion data changed during build. Check your local Mixamo source collection.'}
    if($Model){
        Write-Host 'Preparing the avatar, materials, rig and spring bones...'
        & ./prepare-life.ps1 -Engine $Engine -Model $Model
    } else {Write-Host 'Keeping the existing character and rig.'}
    if($Verify){
        & dotnet artifacts/voice/Companion.Core.dll --self-test artifacts/setup-voice-test.txt
        if($LASTEXITCODE){throw 'Conversation self-test failed. See artifacts/setup-voice-test.txt.'}
        & ./desktop.ps1 -Engine $Engine -LibrarySmoke
        $checks=@('MIXAMO clips=204 bones=52','MIXAMO validated samples=\d+ valid=1','HAND motion=Mixamo','DESKTOP PASS MIXAMO')
        if((Get-Content -LiteralPath "$saved/AvatarPath.txt" -Raw) -match '^/Game/Private/Life/'){
            $checks+='DESKTOP retarget native IK'
        }
        foreach($pattern in $checks){
            if(!(Select-String -LiteralPath artifacts/desktop.log -Pattern $pattern -Quiet)){throw "Missing animation check $pattern. See artifacts/desktop.log."}
        }
        Write-Host 'Conversation and animation checks passed.'
    }
    Write-Host 'Companion is ready. To open Studio later, run ./desktop.ps1 -Menu'
    if($Run){& ./desktop.ps1 -Engine $Engine -Menu}
} finally {Pop-Location}
