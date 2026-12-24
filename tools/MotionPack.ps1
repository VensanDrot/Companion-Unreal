#requires -Version 7.2
# A private, data-only copy of the two runtime banks for the current library.
# No raw exports, saved state, credentials, project config or executable files.
[CmdletBinding(DefaultParameterSetName='Install')]
param(
    [string]$Pack,
    [Parameter(Mandatory,ParameterSetName='Export')][switch]$Export,
    [Parameter(ParameterSetName='Export')][string]$Model,
    [Parameter(Mandatory,ParameterSetName='Verify')][switch]$VerifyOnly,
    [Parameter(ParameterSetName='Install')][switch]$SkipAvatar,
    [Parameter(Mandatory,ParameterSetName='Installed')][switch]$Installed
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$saved=Join-Path $root 'apps/Companion.Unreal/Saved'
$local=Join-Path $root 'local'
if(!$Pack){$Pack=Join-Path $local 'Companion-Transfer.zip'}
$Pack=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Pack)
# Content pins cover the full payload including order, titles and every frame.
# Update both entries when intentionally releasing a new reference bank.
$banks=[ordered]@{
    'DesktopMotions.bytes'=@(18133611,'A8C00CE42C0DA77AC90DACFFE87FF86BF9FF21C01E2CFA3C66548757789D551C')
    'HandMotion.bytes'=@(65876,'5A51D3D2F6041BCBCE10BD275D68C61AA16781EDBE0BDCE07957B6C224DEC2A3')
}
function Test-ReferenceBanks {
    foreach($name in $banks.Keys){
        $path=Join-Path $saved $name
        if(!(Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-Item -LiteralPath $path).Length -ne $banks[$name][0] -or
            (Get-FileHash -LiteralPath $path).Hash -ne $banks[$name][1]){return $false}
    }
    return $true
}
if($Installed){return (Test-ReferenceBanks)}
if($Export){
    if(!(Test-ReferenceBanks)){throw 'This checkout does not have the expected 204-clip and four-track banks.'}
    if(Test-Path -LiteralPath $Pack){throw 'Transfer pack already exists. Use a different -Pack destination.'}
    if($Model){
        $avatar=Get-Item -LiteralPath $Model
        if($avatar.Extension -ne '.vrm' -or $avatar.Length -lt 28 -or $avatar.Length -gt 200MB){throw 'Expected a VRM up to 200 MB.'}
    }
    [void][IO.Directory]::CreateDirectory((Split-Path $Pack))
    $partial=$Pack+'.'+[guid]::NewGuid().ToString('N')+'.partial'
    try {
        $zip=[IO.Compression.ZipFile]::Open($partial,'Create')
        try {
            foreach($name in $banks.Keys){
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $saved $name),$name)
            }
            if($Model){[void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$avatar.FullName,'Avatar.vrm')}
        } finally { $zip.Dispose() }
        $null=& $PSCommandPath -VerifyOnly -Pack $partial
        [IO.File]::Move($partial,$Pack)
    } finally { [IO.File]::Delete($partial) }
    Write-Host "Private transfer pack ready at $Pack"
    return
}

# Do not extract arbitrary ZIP paths. Validate every entry before writing.
$zip=[IO.Compression.ZipFile]::OpenRead($Pack)
$data=@{}
try {
    foreach($entry in $zip.Entries){
        $name=$entry.FullName
        if($data.ContainsKey($name)){throw 'Duplicate entry in transfer pack.'}
        if($name -ceq 'Avatar.vrm'){
            if($entry.Length -lt 28 -or $entry.Length -gt 200MB){throw 'Invalid avatar length.'}
        } elseif($name -cnotin $banks.Keys -or $entry.Length -ne $banks[$name][0]) {
            throw 'Unexpected file or length in transfer pack.'
        }
        $bytes=[byte[]]::new($entry.Length)
        $stream=$entry.Open()
        try {
            $at=0
            while($at -lt $bytes.Length){
                $read=$stream.Read($bytes,$at,$bytes.Length-$at)
                if(!$read){throw 'Truncated transfer pack.'}
                $at+=$read
            }
            if($stream.ReadByte() -ne -1){throw 'Oversize transfer entry.'}
        } finally { $stream.Dispose() }
        if($banks.Contains($name)){
            if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)) -ne $banks[$name][1]){
                throw "Corrupt or incompatible motion data in $name."
            }
        } elseif([Text.Encoding]::ASCII.GetString($bytes,0,4) -cne 'glTF' -or
                 [BitConverter]::ToUInt32($bytes,4) -ne 2 -or [BitConverter]::ToUInt32($bytes,8) -ne $bytes.Length){
            throw 'Invalid embedded avatar. Supply a self-contained VRM.'
        }
        $data[$name]=$bytes
    }
} finally { $zip.Dispose() }
$destinations=@{}
foreach($name in $banks.Keys){
    if(!$data.ContainsKey($name)){throw "Missing $name in transfer pack."}
    $destinations[$name]=Join-Path $saved $name
}
$hasAvatar=$data.ContainsKey('Avatar.vrm')
if(!$VerifyOnly){
    if($hasAvatar -and !$SkipAvatar){$destinations['Avatar.vrm']=Join-Path $local 'Avatar.vrm'}
    foreach($name in $destinations.Keys){
        $path=$destinations[$name]
        if((Test-Path -LiteralPath $path) -and (Get-FileHash -LiteralPath $path).Hash -ne
            [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data[$name]))){
            throw "Existing file differs, preserving it. Back up and move it first: $path"
        }
    }
    foreach($name in $destinations.Keys){
        $path=$destinations[$name]
        if(Test-Path -LiteralPath $path){continue}
        [void][IO.Directory]::CreateDirectory((Split-Path $path))
        $temp=$path+'.'+[guid]::NewGuid().ToString('N')+'.partial'
        try { [IO.File]::WriteAllBytes($temp,$data[$name]); [IO.File]::Move($temp,$path) }
        finally { [IO.File]::Delete($temp) }
    }
}
[pscustomobject]@{Clips=204;HandTracks=4;HasAvatar=$hasAvatar}
