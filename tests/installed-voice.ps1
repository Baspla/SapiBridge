param([string]$OutputPath)
$ErrorActionPreference='Stop'
$s=New-Object -ComObject SAPI.SpVoice
$voices=@($s.GetVoices() | Where-Object { $_.Id -like '*\SapiBridge-sbm-*' -and $_.Id -notlike "*\SapiBridge-$env:SAPIBRIDGE_TEST_EXCLUDE" })
if ($voices.Count -ne 2) { throw "Expected two installed voices, got $($voices.Count)" }
foreach ($v in $voices) {
    $s.Voice=$v
    $name=$v.GetDescription()
    $path=$OutputPath.Replace('.wav',"-$name.wav")
    $text=if ($name -eq 'JapaneseTest') { -join [char[]](0x3053,0x3093,0x306b,0x3061,0x306f,0x3002) }
          elseif ($name -eq 'GermanTest') { 'Hallo aus Berlin.' } else { 'Hello from SapiBridge.' }
    $stream=New-Object -ComObject SAPI.SpFileStream
    $stream.Open($path,3,$false)
    try {
        $s.AudioOutputStream=$stream
        $s.Speak($text) | Out-Null
    } finally { $stream.Close() }
    if ((Get-Item $path).Length -lt 1000) { throw "No synthesized audio for $name" }
}
$voices | ForEach-Object { $_.Id }
