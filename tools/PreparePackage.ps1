#requires -Version 7.2
# Create an isolated cook project. Never point the cooker at the full user gallery.
param([Parameter(Mandatory)][string]$DataRoot, [Parameter(Mandatory)][string]$Work)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$src=Join-Path (Split-Path $PSScriptRoot) 'apps/Companion.Unreal'
$data=Join-Path $DataRoot 'apps/Companion.Unreal'
$saved="$data/Saved"
$avatar=[IO.File]::ReadAllText("$saved/AvatarPath.txt").Trim()
if($avatar -cnotmatch '^/Game/Private/Life/V([0-9a-f]{16})/Avatar/SkeletalMeshes/Avatar\.Avatar$'){
    throw 'Select a prepared VRM before packaging.'
}
$id=$Matches[1]
$rig=[IO.File]::ReadAllText("$saved/Rig_$id.txt").Trim()
if($rig -cnotmatch '^/Game/Private/Retarget/(R[0-9a-f]{12})/RTG_Companion\.RTG_Companion$'){throw 'Invalid VRM rig.'}
$rid=$Matches[1]
if(!(Test-Path -LiteralPath "$data/Content/Private/Life/V$id/Avatar/SkeletalMeshes/Avatar.uasset") -or
   !(Test-Path -LiteralPath "$data/Content/Private/Retarget/$rid/RTG_Companion.uasset")){throw 'Prepare the selected VRM again.'}
if(Test-Path -LiteralPath "$Work/Content/Private"){
    foreach($pair in @(@('Life',"V$id"),@('Retarget',$rid))){
        $found=@(Get-ChildItem -LiteralPath "$Work/Content/Private/$($pair[0])" -Directory)
        if($found.Count -ne 1 -or $found[0].Name -cne $pair[1]){throw 'The staging folder belongs to another avatar. Start a fresh build.'}
    }
}
function Copy-Tree([string]$From,[string]$To,[string[]]$Options=@()){
    & robocopy.exe $From $To /E /XJ /R:1 /W:1 /NP /NFL /NDL /NJH /NJS @Options
    if($LASTEXITCODE -ge 8){throw "Copy failed for $From"}
}
[void][IO.Directory]::CreateDirectory("$Work/Config")
Copy-Item -LiteralPath "$src/Companion.uproject" -Destination "$Work/Companion.uproject"
Copy-Tree "$src/Source" "$Work/Source"
Copy-Tree "$src/Build/Windows" "$Work/Build/Windows"
Copy-Tree "$data/Content" "$Work/Content" @('/XD','Private','Movies','Developers','Collections','__ExternalActors__','__ExternalObjects__')
foreach($dir in "Life/V$id","Retarget/$rid"){
    Copy-Tree "$data/Content/Private/$dir" "$Work/Content/Private/$dir"
}
$bundle="$Work/Content/CompanionData"
[void][IO.Directory]::CreateDirectory($bundle)
foreach($file in 'DesktopMotions.bytes','HandMotion.bytes',"Motion_$id.txt","Rig_$id.txt"){
    Copy-Item -LiteralPath "$saved/$file" -Destination "$bundle/$file"
}
[IO.File]::WriteAllText("$bundle/AvatarPath.txt",$avatar)
[IO.File]::WriteAllText("$bundle/RetargetPath.txt",$rig)
[IO.File]::WriteAllText("$bundle/Model_Bundled.txt",$avatar)
[IO.File]::WriteAllText("$bundle/Model_Bundled.label",'Bundled avatar')
foreach($file in 'DefaultGameplayTags.ini','DefaultInput.ini','DefaultNetworkPrediction.ini'){
    Copy-Item -LiteralPath "$data/Config/$file" -Destination "$Work/Config/$file"
}
$engine=Get-Content -LiteralPath "$src/Config/DefaultEngine.template" -Raw
$engine=$engine.Replace('GameDefaultMap=/Engine/Maps/Entry',"GameDefaultMap=/Engine/Maps/Entry"+[char]10+'GlobalDefaultGameMode=/Script/Companion.DesktopMode')
$settings=Get-Content -LiteralPath "$data/Config/DefaultEngine.ini" -Raw
foreach($section in 'Engine.DataDrivenConsoleVariableSettings','PoseSearch.PoseSearchSettings'){
    $block=[regex]::Match($settings,'(?ms)^'+[regex]::Escape("[/Script/$section]")+'.*?(?=^\[|\z)')
    if(!$block.Success){throw "Missing sample settings $section"}
    $engine+=[string][char]10+$block.Value
}
$engine+=@'

[/Script/WindowsTargetPlatform.WindowsTargetSettings]
DefaultGraphicsRHI=DefaultGraphicsRHI_DX11
!D3D12TargetedShaderFormats=ClearArray
!D3D11TargetedShaderFormats=ClearArray
+D3D11TargetedShaderFormats=PCD3D_SM5

[/Script/AndroidFileServerEditor.AndroidFileServerRuntimeSettings]
bEnablePlugin=False
bAllowNetworkConnection=False

[/Script/Engine.GameUserSettings]
bUseVSync=False
'@
[IO.File]::WriteAllText("$Work/Config/DefaultEngine.ini",$engine)
$game=Get-Content -LiteralPath "$src/Config/DefaultGame.ini" -Raw
$game+=@'

[/Script/UnrealEd.ProjectPackagingSettings]
bSkipMovies=True
bCookAll=False
bSkipEditorContent=True
IncludeDebugFiles=False
+DirectoriesToAlwaysCook=(Path="/Game/Blueprints")
+DirectoriesToAlwaysCook=(Path="/Game/Characters/UEFN_Mannequin")
+DirectoriesToAlwaysCook=(Path="/Game/Private")
+DirectoriesToAlwaysCook=(Path="/Engine/BasicShapes")
+DirectoriesToAlwaysStageAsUFS=(Path="CompanionData")
'@
[IO.File]::WriteAllText("$Work/Config/DefaultGame.ini",$game)
[IO.File]::WriteAllText("$Work/Config/DefaultGameUserSettings.ini",@'
[/Script/Engine.GameUserSettings]
bUseVSync=False
ResolutionSizeX=400
ResolutionSizeY=400
LastUserConfirmedResolutionSizeX=400
LastUserConfirmedResolutionSizeY=400
FullscreenMode=2
LastConfirmedFullscreenMode=2
Version=5
'@)
