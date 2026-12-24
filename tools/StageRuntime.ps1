#requires -Version 7.2
param([Parameter(Mandatory)][string]$Engine,[Parameter(Mandatory)][string]$Out,[string]$Destination)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$stage="$Out/Staged/Windows"
$dest=if($Destination){$Destination}else{"$Out/Product"}
if(Test-Path -LiteralPath $dest){throw 'Use an empty product folder to avoid including stale files.'}
$manifest=Get-Content -LiteralPath "$stage/Manifest_UFSFiles_Win64.txt"
$private=@($manifest | Where-Object {$_ -match '^Companion/Content/Private/'})
$id=[IO.File]::ReadAllText("$Out/Companion/Content/CompanionData/AvatarPath.txt").Split('/')[4]
$rig=[IO.File]::ReadAllText("$Out/Companion/Content/CompanionData/RetargetPath.txt").Split('/')[4]
if(!$private.Count -or ($private | Where-Object {$_ -notmatch "^Companion/Content/Private/(Life/$id|Retarget/$rig)/"})){
    throw 'Cook contains an unexpected private model or rig.'
}
foreach($pattern in "Life/$id/Avatar/SkeletalMeshes/Avatar.uasset","Retarget/$rig/RTG_Companion.uasset",
    'CompanionData/DesktopMotions.bytes','CompanionData/HandMotion.bytes','Blueprints/SandboxCharacter_CMC.uasset'){
    if(!($manifest -like "*$pattern*")){throw "Missing packaged asset $pattern"}
}
function Copy-Payload([string]$Source,[string]$Destination,[string[]]$Options=@()){
    & robocopy.exe $Source $Destination /E /XJ /R:1 /W:1 /NP /NFL /NDL /NJH /NJS @Options
    if($LASTEXITCODE -ge 8){throw "Staging failed for $Source"}
}
Copy-Payload $stage $dest @('/XF','Manifest_*.txt','*.pdb','/XD','Saved','Intermediate')
$studio="$dest/Companion/Studio"
Copy-Payload "$Out/Studio" $studio @('/XD','win-x86','win-arm64','/XF','*.pdb')
$bin="$dest/Companion/Binaries/Win64"
$redist="$Engine/Binaries/ThirdParty/AppLocalDependencies/Win64/x64"
foreach($folder in $bin,$studio,$dest){
    Copy-Item -Path "$redist/Microsoft.VC.CRT/*.dll" -Destination $folder
}
Copy-Item -Path "$redist/DirectX/*.dll" -Destination $bin
[void][IO.Directory]::CreateDirectory("$dest/Companion/Build/Windows")
Copy-Item -LiteralPath "$Out/Companion/Build/Windows/Application.ico" -Destination "$dest/Companion/Build/Windows/Application.ico"
foreach($file in "$dest/Companion.exe","$bin/Companion-Win64-Shipping.exe","$bin/vcruntime140.dll",
    "$studio/Companion.Core.exe","$studio/coreclr.dll","$studio/PresentationFramework.dll","$studio/whisper/ggml-base.bin",
    "$studio/runtimes/win-x64/whisper.dll","$dest/Companion/Content/Paks/Companion-Windows.ucas"){
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing runtime file $file"}
}
$forbidden=Get-ChildItem -LiteralPath $dest -Recurse -File | Where-Object {
    $_.Name -match '^(UnrealEditor|companion\.id|\.env)|\.(memory|vrm|glb|fbx|uasset|bytes|sqlite3|db|pdb|log|py|ps1|uproject)$'
}
if($forbidden){throw 'Private or build-only files detected in product.'}
Write-Host "Verified app-local payload in $dest."
