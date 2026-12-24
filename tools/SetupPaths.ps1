# Return the Engine directory regardless of whether the caller supplied UE_5.9 or UE_5.9/Engine.
function Find-CompanionEngine([string]$Engine) {
    $paths=if($Engine){$Engine}else{
        "$env:USERPROFILE/Epic Games/UE_5.9/Engine"
        "$env:ProgramFiles/Epic Games/UE_5.9/Engine"
        $manifest="$env:ProgramData/Epic/UnrealEngineLauncher/LauncherInstalled.dat"
        if(Test-Path -LiteralPath $manifest){
            $items=(Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json).InstallationList
            foreach($entry in $items){if($entry.AppName -eq 'UE_5.9'){$entry.InstallLocation}}
        }
        $key=Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue
        if($key.InstalledDirectory){$key.InstalledDirectory}
    }
    foreach($path in $paths){
        if(!$path){continue}
        $folder=$path
        if(Test-Path -LiteralPath "$path/Engine/Build/Build.version"){$folder="$path/Engine"}
        if(!(Test-Path -LiteralPath "$folder/Build/Build.version")){continue}
        $version=Get-Content -LiteralPath "$folder/Build/Build.version" -Raw | ConvertFrom-Json
        if($version.MajorVersion -eq 5 -and $version.MinorVersion -eq 9 -and
           (Test-Path -LiteralPath "$folder/Build/BatchFiles/Build.bat") -and
           (Test-Path -LiteralPath "$folder/Binaries/Win64/UnrealEditor.exe") -and
           (Test-Path -LiteralPath "$folder/Binaries/Win64/UnrealEditor-Cmd.exe")){
            return (Get-Item -LiteralPath $folder).FullName
        }
    }
    throw 'Install Unreal Engine 5.9 with Epic Games Launcher or supply -Engine "D:\Epic Games\UE_5.9\Engine".'
}

function Find-CompanionSample([string]$Sample) {
    $paths=if($Sample){$Sample}else{
        $docs=[Environment]::GetFolderPath('MyDocuments')
        "$docs/Unreal Projects/GameAnimationSample"
        "$env:USERPROFILE/Documents/Unreal Projects/GameAnimationSample"
        Get-ChildItem -LiteralPath "$docs/Unreal Projects" -Directory -Filter 'GameAnimationSample*' -ErrorAction SilentlyContinue |
            Select-Object -ExpandProperty FullName
    }
    foreach($path in $paths){
        if(!(Test-Path -LiteralPath $path -PathType Container)){continue}
        $project=Get-ChildItem -LiteralPath $path -File -Filter '*.uproject' | Select-Object -First 1
        if(!$project -or (Get-Content -LiteralPath $project.FullName -Raw | ConvertFrom-Json).EngineAssociation -ne '5.9'){continue}
        $required=@(
            'Content/Blueprints/SandboxCharacter_CMC.uasset',
            'Content/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.uasset',
            'Content/Characters/UEFN_Mannequin/Animations/Jump/M_Neutral_Jump_Loop_Fall.uasset',
            'Content/Characters/UEFN_Mannequin/Animations/Interactions/Bench/M_interaction_bench_idle_loop.uasset',
            'Config/DefaultEngine.ini','Config/DefaultGameplayTags.ini','Config/DefaultInput.ini','Config/DefaultNetworkPrediction.ini'
        )
        if(!($required | Where-Object {!(Test-Path -LiteralPath (Join-Path $path $_) -PathType Leaf)})){
            return (Get-Item -LiteralPath $path).FullName
        }
    }
    throw 'Create Epic Game Animation Sample for UE 5.9 from Fab, or pass -Sample with its project folder. https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016'
}
