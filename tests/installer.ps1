# Run explicitly in elevated 64-bit Windows PowerShell on a clean test machine.
param([Parameter(Mandatory)][string]$ModelFile,[string]$JapaneseFile,[string]$PreviousMsi,[string]$PreserveVoice)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$log="$root\build\installer-test.txt"
$msi="$root\build\SapiBridge-Setup-x64.msi"
$folder="$env:ProgramFiles\SapiBridge"
$preserved=@{}
if ($PreserveVoice) {
    if ($PreserveVoice -notmatch '^sbm-\{[a-f0-9-]{36}\}$') { throw 'Invalid staged voice ID' }
    foreach ($view in 'Registry32','Registry64') {
        $db=[Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine',$view)
        $key=$db.OpenSubKey("Software\Microsoft\Speech\Voices\Tokens\SapiBridge-$PreserveVoice")
        if (!$key) { throw 'Expected staged voice not found' }
        $file=$key.GetValue('ConfigPath')
        if (!$file -or $file -notlike "$root\build\*\profiles\$PreserveVoice.json") { throw 'Expected a separate staged profile' }
        $preserved[$view]=(Get-FileHash -LiteralPath $file).Hash
        $key.Dispose()
        $db.Dispose()
    }
}
function Assert-Clean {
    if (Test-Path -LiteralPath $folder) { throw "Installation directory exists: $folder" }
    foreach ($view in 'Registry32','Registry64') {
        foreach ($hive in 'LocalMachine','CurrentUser') {
            $db=[Microsoft.Win32.RegistryKey]::OpenBaseKey($hive,$view)
            if ($db.OpenSubKey('Software\Classes\CLSID\{B763DB86-45EA-47AC-9144-3791FA21AC60}')) { throw "Class exists $hive $view" }
            $tokens=$db.OpenSubKey('Software\Microsoft\Speech\Voices\Tokens')
            if ($tokens) {
                foreach ($id in ($tokens.GetSubKeyNames() -like 'SapiBridge-*')) {
                    if (!$PreserveVoice -or $hive -ne 'LocalMachine' -or $id -ne "SapiBridge-$PreserveVoice") { throw "Token exists $hive $view" }
                }
                if ($PreserveVoice -and $hive -eq 'LocalMachine') {
                    $file=$tokens.OpenSubKey("SapiBridge-$PreserveVoice").GetValue('ConfigPath')
                    if ((Get-FileHash -LiteralPath $file).Hash -ne $preserved[$view]) { throw 'Staged profile changed' }
                }
            }
            $db.Dispose()
        }
    }
    if (Get-ChildItem 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall' | Where-Object { $_.GetValue('DisplayName') -in @('SapiBridge','SapiBridge Offline') }) { throw 'Existing MSI registration' }
}
function Invoke-Installer($action) {
    $p=Start-Process "$env:windir\System32\msiexec.exe" -ArgumentList "/$action ""$msi"" /qn /norestart /l*v ""$root\build\msi-$action.log""" -WindowStyle Hidden -PassThru -Wait
    "MSI $action exit $($p.ExitCode)" | Add-Content $log
    if ($p.ExitCode -ne 0) { throw "MSI $action failed $($p.ExitCode)" }
}
function Add-TestVoice($model,$voice,$language,$name) {
    $argsText="--add $model $voice $language $name"
    $p=Start-Process "$folder\SapiBridge Manager.exe" -ArgumentList $argsText -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode) { throw "Manager registration failed for $model" }
}
function Copy-TestModel($source,$id,$hash) {
    if ((Get-FileHash -LiteralPath $source).Hash -ne $hash) { throw 'Fixture checksum mismatch' }
    Copy-Item -LiteralPath $source -Destination "$folder\models\$id.gguf"
    [IO.File]::WriteAllText("$folder\models\$id.gguf.managed",'SapiBridge')
}
'Starting' | Set-Content $log
try {
    Assert-Clean
    $target=$msi
    if ($PreviousMsi) { $msi=(Resolve-Path -LiteralPath $PreviousMsi).Path }
    Invoke-Installer i
    try {
        New-Item -ItemType Directory -Force "$folder\models" | Out-Null
        Copy-TestModel $ModelFile 'qwen3-tts-0.6b-q8_0' 'f606ea3981aa42762b16db9a94826d2d560eb60f0b102001618f40d5a2f78cc6'
        Add-TestVoice qwen3-tts-0.6b-q8_0 ryan en EnglishTest
        if ($JapaneseFile) {
            Copy-TestModel $JapaneseFile 'irodori-tts-q4_k' 'a1c174f4552817e84dd6a2a020bc3d0589fd7f30d0c3db53ad04a1e69fb5dbfd'
            Add-TestVoice irodori-tts-q4_k none ja JapaneseTest
        } else { Add-TestVoice qwen3-tts-0.6b-q8_0 serena de GermanTest }
        if ($PreviousMsi) {
            $before=Get-ChildItem "$folder\profiles\*.json" | Get-FileHash
            if ($before.Count -ne 2) { throw 'Expected two profiles before upgrade' }
            $old=$msi
            $msi=$target
            try { Invoke-Installer i } catch { $msi=$old; throw }
            if ((Get-Item "$folder\SapiBridge Manager.exe").VersionInfo.ProductVersion -ne '0.3.0') { throw 'Manager upgrade failed' }
            foreach ($profile in $before) {
                if ((Get-FileHash $profile.Path).Hash -ne $profile.Hash) { throw 'Voice ID or settings changed' }
            }
            if ((Get-FileHash "$folder\models\qwen3-tts-0.6b-q8_0.gguf").Hash -ne 'f606ea3981aa42762b16db9a94826d2d560eb60f0b102001618f40d5a2f78cc6') { throw 'Installed model changed' }
            'Upgrade preserved profiles and model' | Add-Content $log
        }
        $env:SAPIBRIDGE_TEST_EXCLUDE=$PreserveVoice
        foreach ($system in 'System32','SysWOW64') {
            $result=& "$env:windir\$system\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\installed-voice.ps1" "$root\build\$system.wav" 2>&1
            $result | Add-Content $log
            if ($LASTEXITCODE) { throw "Failed $system synthesis" }
        }
    } finally { Invoke-Installer x }
    Assert-Clean
    'Passed' | Add-Content $log
} catch {
    $_ | Out-String | Add-Content $log
    exit 1
}
