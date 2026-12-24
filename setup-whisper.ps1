$ErrorActionPreference='Stop'
$dir=Join-Path $PSScriptRoot 'local/whisper'
[void][IO.Directory]::CreateDirectory($dir)
$model=Join-Path $dir 'ggml-base.bin'
$hash='60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe'
if(!(Test-Path -LiteralPath $model) -or (Get-FileHash -LiteralPath $model).Hash -ne $hash){
    $part="$model.$PID.part"
    curl.exe --proto '=https' --proto-redir '=https' --fail -sSL --retry 2 -o $part 'https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin'
    if($LASTEXITCODE -or (Get-FileHash -LiteralPath $part).Hash -ne $hash){throw 'Whisper model download or verification failed.'}
    Move-Item -LiteralPath $part -Destination $model -Force
}
Write-Output 'Verified multilingual Whisper base.'
