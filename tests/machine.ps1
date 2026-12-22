$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot\.."
$manage='.\scripts\voices.ps1'
if (& $manage list -Scope Machine) { throw 'Existing installation' }
if (Test-Path 'HKLM:\Software\Classes\CLSID\{B763DB86-45EA-47AC-9144-3791FA21AC60}') { throw 'Existing class' }
try {
    & $manage install -Scope Machine
    $s=New-Object -ComObject SAPI.SpVoice
    $voice=$s.GetVoices() | Where-Object { $_.Id -like '*\SapiBridge-test' } | Select-Object -First 1
    if (!$voice) { throw 'Enumeration failed' }
    $s.Voice=$voice
    $voice.Id | Set-Content build/machine.txt
} finally {
    & $manage uninstall -Scope Machine
}
