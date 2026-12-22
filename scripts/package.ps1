param([switch]$Runtime,[switch]$Offline,[string]$ModelFile,[switch]$StageOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$stage="$root\build\release-$([guid]::NewGuid())"
foreach ($folder in 'x64','x86','scripts','config') {
    New-Item -ItemType Directory -Path "$stage\$folder" | Out-Null
}
foreach ($arch in 'x64','x86') {
    foreach ($file in 'host.exe','verify.exe','SapiBridge.dll') {
        Copy-Item "$root\build\$arch-release\Release\$file" "$stage\$arch"
    }
}
Copy-Item "$root\scripts\voices.ps1" "$stage\scripts"
Copy-Item "$root\config\voices.example.json" "$stage\config"
Copy-Item "$root\README.md","$root\THIRD_PARTY.txt" $stage
$name='SapiBridge-windows'
if ($Runtime -or $Offline) {
    $name='SapiBridge-Standalone'
    $zip="$root\build\speech-0.20.0.zip"
    if (!(Test-Path $zip)) {
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/nyosegawa/speech.cpp/releases/download/v0.20.0/speech-0.20.0-windows-x64-vulkan.zip' -OutFile $zip
    }
    if ((Get-FileHash $zip).Hash -ne 'cf375bfb105aa46ec982c041cd03826d7ff8aff98e31d2cc5cb103bafa3f30c2') {
        throw 'Unexpected speech.cpp archive checksum'
    }
    Expand-Archive $zip "$stage\runtime"
    New-Item -ItemType Directory "$stage\models" | Out-Null
    if ($Offline) {
        $model="$stage\models\qwen3-tts-0.6b.gguf"
        if ($ModelFile) { Copy-Item -LiteralPath $ModelFile -Destination $model }
        else {
            Invoke-WebRequest -UseBasicParsing -Uri 'https://huggingface.co/sakasegawa/Qwen3-TTS-12Hz-0.6B-CustomVoice-GGUF/resolve/main/Qwen3-TTS-12Hz-0.6B-CustomVoice-Q8_0.gguf' -OutFile $model
        }
        if ((Get-FileHash $model).Hash -ne 'f606ea3981aa42762b16db9a94826d2d560eb60f0b102001618f40d5a2f78cc6') {
            throw 'Unexpected Qwen model checksum'
        }
        Copy-Item "$root\config\voices.managed.json" "$stage\config"
    }
    Copy-Item "$root\build\x64-release\Release\SapiBridge.Host.exe" $stage
    Copy-Item "$root\build\x64-release\Release\SapiBridge Manager.exe" $stage
    Copy-Item "$root\build\x64-release\Release\SapiBridge Cleanup.exe" $stage
    Copy-Item "$root\licenses" $stage -Recurse
    '{"idle_seconds":300}' | Set-Content "$stage\runtime.json" -Encoding ASCII
}
if (!$StageOnly) {
    Compress-Archive "$stage\*" "$root\build\$name.zip" -CompressionLevel Fastest -Force
}
$stage
