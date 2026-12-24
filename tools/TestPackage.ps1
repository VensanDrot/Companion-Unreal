#requires -Version 7.2
# Exercise a Shipping layout (staged or extracted from the MSI) without live accounts.
param([Parameter(Mandatory)][string]$AppFolder,[Parameter(Mandatory)][string]$Results)
$ErrorActionPreference='Stop'
$AppFolder=(Resolve-Path -LiteralPath $AppFolder).Path
$Results=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Results)
if(Test-Path -LiteralPath $Results){throw 'Choose a new results directory for this run.'}
[void][IO.Directory]::CreateDirectory($Results)
function Invoke-OfflineTest([string]$Exe,[string]$Options,[string]$Marker) {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$Exe
    $start.WorkingDirectory=Split-Path $Exe
    $start.UseShellExecute=$false
    $start.WindowStyle='Hidden'
    $start.Arguments=$Options
    # Child processes must find their packaged dependencies on their own.
    $start.Environment['PATH']="$env:SystemRoot\System32;$env:SystemRoot"
    $start.Environment['DOTNET_ROOT']="$Results/no-global-dotnet"
    foreach($key in 'OPENAI_API_KEY','ELEVENLABS_API_KEY','UE_ROOT','UE_ENGINE_DIRECTORY'){
        [void]$start.Environment.Remove($key)
    }
    $process=[Diagnostics.Process]::Start($start)
    try {
        if(!$process.WaitForExit(180000)){throw "Test timed out. See $Results (PID $($process.Id))."}
        if($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $Marker)){throw "Missing success marker $Marker (exit $($process.ExitCode))."}
        $summary=[IO.File]::ReadAllText($Marker).Trim()
        if($summary -notmatch '^PASS\b'){throw "Standalone check failed for $Marker. $summary"}
        Write-Host $summary
    } finally {$process.Dispose()}
}
$voice="$Results/worker.txt"
Invoke-OfflineTest "$AppFolder/Companion/Studio/Companion.Core.exe" "--self-test ""$voice""" $voice
foreach($name in 'Library','Voice','Studio'){
    $dir="$Results/$name"
    $mark=if($name -eq 'Library'){'Package'}else{$name}
    $argsLine="-windowed -ResX=400 -ResY=400 -nosplash -nosound -NoScreenMessages -unattended -CompanionSmoke -$($name)Smoke -UserDir=""$dir"""
    Invoke-OfflineTest "$AppFolder/Companion.exe" $argsLine "$dir/Saved/$($mark)Test.txt"
}
$ui=[IO.File]::ReadAllText("$Results/Studio/Saved/Gallery/Checks/live.txt")
if($ui -notmatch 'PASS 204 motion starts'){throw 'Studio did not exercise all 204 clips.'}
Write-Host ($ui.Trim().Split([char]10)[-1])
