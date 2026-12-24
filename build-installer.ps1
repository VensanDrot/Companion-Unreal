#requires -Version 7.2
# Build on the development PC. The destination PC needs only the private MSI.
[CmdletBinding()]
param(
    [string]$Engine,
    [ValidatePattern('^\d{1,3}\.\d{1,3}\.\d{1,5}$')][string]$Version='0.3.0',
    [string]$DataRoot=$PSScriptRoot
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
if(!$IsWindows -or ![Environment]::Is64BitProcess){throw 'Use 64-bit PowerShell 7 on Windows.'}
$DataRoot=(Resolve-Path -LiteralPath $DataRoot).Path
. "$PSScriptRoot/tools/SetupPaths.ps1"
$Engine=Find-CompanionEngine $Engine
$out="$PSScriptRoot/artifacts/installer/$Version"
$work="$out/Companion"
$project="$work/Companion.uproject"
if(Test-Path -LiteralPath $out){throw "Use a new -Version or move this previous build first: $out"}
if(!(& "$DataRoot/tools/MotionPack.ps1" -Installed)){throw 'Run full desktop setup to install the reference animation library first.'}
$model="$DataRoot/local/whisper/ggml-base.bin"
if(!(Test-Path -LiteralPath $model) -or (Get-FileHash -LiteralPath $model).Hash -ne '60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe'){
    throw 'Run setup-whisper.ps1 on the source project before packaging.'
}

function Invoke-BuildStep([string]$Step,[string]$Exe,[string[]]$Options) {
    $log="$out/$Step.log"
    Write-Host "$Step  $log"
    & $Exe @Options *> $log
    if($LASTEXITCODE -ne 0){
        Get-Content -LiteralPath $log -Tail 20
        throw "$Step failed. See $log"
    }
}
Push-Location $PSScriptRoot
try {
    & ./tools/PreparePackage.ps1 -DataRoot $DataRoot -Work $work
    Invoke-BuildStep 'wix-tool' 'dotnet' @('tool','install','wix','--version','5.0.2','--tool-path',"$out/wix",'--source','https://api.nuget.org/v3/index.json')
    $build="$Engine/Build/BatchFiles/Build.bat"
    $common=@("-Project=$project",'-WaitMutex','-NoHotReloadFromIDE','-MaxParallelActions=6')
    Invoke-BuildStep 'editor' $build (@('CompanionEditor','Win64','Development')+$common)
    Invoke-BuildStep 'shipping' $build (@('Companion','Win64','Shipping')+$common)
    $uat="$Engine/Build/BatchFiles/RunUAT.bat"
    $uatArgs=@('BuildCookRun',"-project=$project",'-noP4','-utf8output','-unattended','-nocompile',
        '-nocompileuat','-skipbuildeditor','-platform=Win64','-clientconfig=Shipping',
        '-cook','-map=/Engine/Maps/Entry','-stage','-pak','-iostore','-compressed',
        '-nodebuginfo','-NoSign','-package',"-stagingdirectory=$out/Staged")
    Invoke-BuildStep 'cook-stage' $uat $uatArgs
    Invoke-BuildStep 'studio' 'dotnet' @('publish','./apps/Companion.Core/Companion.Core.csproj','--nologo',
        '-c','Release','-r','win-x64','--self-contained','true','-p:PublishSingleFile=false',
        '-p:DebugType=None','-p:DebugSymbols=false','-o',"$out/Studio")
    [void][IO.Directory]::CreateDirectory("$out/Studio/whisper")
    Copy-Item -LiteralPath $model -Destination "$out/Studio/whisper/ggml-base.bin"
    & ./tools/StageRuntime.ps1 -Engine $Engine -Out $out

    $name="Companion-$Version-x64.msi"
    $msi="$out/$name"
    $icon="$PSScriptRoot/apps/Companion.Unreal/Build/Windows/Application.ico"
    Invoke-BuildStep 'installer' "$out/wix/wix.exe" @('build','-arch','x64','-d',"ReleaseVersion=$Version",
        '-d',"Icon=$icon",'-d',"Source=$out/Product",'./tools/installer/Companion.wxs','-o',$msi)
    # Administrative extraction exercises the embedded cabinets without
    # registering an installation or modifying desktop shortcuts.
    $extract="$out/Extracted"
    $options='/a "'+$msi+'" /qn /norestart TARGETDIR="'+$extract+'" /l*v "'+$out+'/extract.log"'
    $process=Start-Process -FilePath "$env:WINDIR/System32/msiexec.exe" -ArgumentList $options -WindowStyle Hidden -PassThru -Wait
    if($process.ExitCode){throw "MSI extraction failed. See $out/extract.log"}
    $launcher=Get-ChildItem -LiteralPath $extract -Recurse -File -Filter 'Companion.exe' | Select-Object -First 1
    if(!$launcher){throw 'Missing packaged launcher.'}
    foreach($file in Get-ChildItem -LiteralPath "$out/Product" -Recurse -File){
        $relative=[IO.Path]::GetRelativePath("$out/Product",$file.FullName)
        $deployed=Join-Path $launcher.DirectoryName $relative
        if((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $deployed).Hash){
            throw "Installed file mismatch for $relative"
        }
    }
    & ./tools/TestPackage.ps1 -AppFolder $launcher.DirectoryName -Results "$out/Checks"
    (Get-FileHash -LiteralPath $msi).Hash.ToLowerInvariant()+"  $name" | Set-Content -LiteralPath "$msi.sha256" -Encoding ascii
    Write-Host "Verified private installer ready at $msi"
} finally {Pop-Location}
