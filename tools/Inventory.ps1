param([string]$EngineRoot = "$env:USERPROFILE\Epic Games\UE_5.9")
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot
$dir = Join-Path $root 'artifacts'
[void][IO.Directory]::CreateDirectory($dir)
$native = Join-Path $EngineRoot 'Templates/TemplateResources/High/Characters/Content/Mannequins/Anims/Unarmed'
$mixamo = Join-Path $root 'local/Mixamo'
$rows = foreach ($folder in @($native,$mixamo)) {
    if (!(Test-Path $folder)) {continue}
    foreach ($file in Get-ChildItem -LiteralPath $folder -File -Recurse) {
        if ($folder -eq $native) {
            if ($file.Extension -ne '.uasset' -or $file.BaseName -notmatch '^(MF_Unarmed_(Jog|Walk)_|MM_(Jump|Idle|Land|Fall_Loop|WallJump|Dash)$)') {continue}
            $source = 'UE template'
        } else {
            if ($file.Extension -ne '.fbx') {continue}
            $stream = $file.OpenRead()
            try {
                $header = [byte[]]::new(23)
                [void]$stream.Read($header,0,23)
                if (![Text.Encoding]::ASCII.GetString($header).StartsWith('Kaydara FBX Binary')) {throw "Invalid binary FBX $file"}
            } finally { $stream.Dispose() }
            $source = 'Mixamo'
        }
        [pscustomobject]@{Source=$source; Name=$file.BaseName; Bytes=$file.Length; File=$file.FullName}
    }
}
$rows | Sort-Object Source,Name | Export-Csv (Join-Path $dir 'animation-inventory.csv')
$rows | Group-Object Source | Select-Object Name,Count
