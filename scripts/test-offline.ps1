param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Package).Path
$m="$root\scripts\voices.ps1"
$dir=Join-Path (Split-Path $PSScriptRoot) "build\offline-test-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $dir | Out-Null
if (Test-Path 'HKCU:\Software\Microsoft\Speech\Voices\Tokens\SapiBridge-*') { throw 'Existing user voices' }
foreach ($view in 'Registry32','Registry64') {
    $db=[Microsoft.Win32.RegistryKey]::OpenBaseKey('CurrentUser',$view)
    if ($db.OpenSubKey('Software\Classes\CLSID\{B763DB86-45EA-47AC-9144-3791FA21AC60}')) { throw 'Existing user engine' }
    $db.Dispose()
}
function Get-Worker {
    Get-Process -Name speech -ErrorAction Ignore | Where-Object Path -eq "$root\runtime\speech.exe"
}
function Get-Broker {
    Get-Process -Name SapiBridge.Host -ErrorAction Ignore | Where-Object Path -eq "$root\SapiBridge.Host.exe"
}
if (Get-Broker) { throw 'Package already in use' }
function Start-Voice($arch,$name,$id,$extra='') {
    $token="HKEY_CURRENT_USER\SOFTWARE\Microsoft\Speech\Voices\Tokens\SapiBridge-local-qwen3-$id"
    $text=if ($id -eq 'ryan') {'Hello, this is a test.'} else {'Gr'+[char]252+[char]223+'e aus K'+[char]246+'ln.'}
    Start-Process "$root\$arch\host.exe" -WindowStyle Hidden -PassThru -ArgumentList "$token ""$dir\$name.wav"" ""$text"" $extra"
}
function Confirm-Render($p,$name) {
    if (!$p.WaitForExit(65000)) { $p.Kill(); throw "Hung $name" }
    if ($p.ExitCode -or (Get-Item "$dir\$name.wav").Length -lt 1000) { throw "Failed $name" }
    "$name rendered in $([int]($p.ExitTime-$p.StartTime).TotalMilliseconds) ms"
}
$settings=[IO.File]::ReadAllBytes("$root\runtime.json")
$oldPath=$env:Path
$oldLocal=$env:LOCALAPPDATA
try {
    '{"idle_seconds":4}' | Set-Content "$root\runtime.json" -Encoding ASCII
    foreach ($arch in 'x64','x86') {
        & $m install -Arch $arch -Config "$root\config\voices.managed.json"
    }
    $env:Path="$env:SystemRoot\System32"
    $env:LOCALAPPDATA=$dir
    $first=Start-Voice x64 english ryan
    $second=Start-Voice x86 german serena-de
    Confirm-Render $first english
    Confirm-Render $second german
    $workers=@(Get-Worker)
    if ($workers.Count -ne 1 -or @(Get-Broker).Count -ne 1) { throw 'Expected one private worker and one broker' }
    $worker=$workers[0]
    Confirm-Render (Start-Voice x64 warm ryan) warm
    if ((Get-Worker).Id -ne $worker.Id) { throw 'Worker was reloaded' }
    $cancel=Start-Voice x86 cancel ryan purge
    if (!$cancel.WaitForExit(3500) -or $cancel.ExitCode) { throw 'Cancellation failed' }
    Confirm-Render (Start-Voice x64 recovery ryan) recovery
    $broker=Get-Broker
    $worker=Get-Worker
    if (!$broker.WaitForExit(7500) -or !$worker.WaitForExit(3000)) { throw 'Idle shutdown failed' }
    'Offline integration passed'
} finally {
    $env:Path=$oldPath
    $env:LOCALAPPDATA=$oldLocal
    [IO.File]::WriteAllBytes("$root\runtime.json",$settings)
    foreach ($arch in 'x64','x86') { & $m uninstall -Arch $arch }
}
