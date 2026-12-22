param(
 [ValidateSet('install','list','remove','uninstall')]$Action='list',
 [ValidateSet('User','Machine')]$Scope='User',
 [ValidateSet('x64','x86')]$Arch='x64',
 [ValidateSet('Debug','Release')]$Mode='Debug',
 [string]$Config, [string]$Id, [switch]$Sync
)
$ErrorActionPreference='Stop'
$root = Split-Path $PSScriptRoot
$clsid='{B763DB86-45EA-47AC-9144-3791FA21AC60}'
$hive=if ($Scope -eq 'User') {'CurrentUser'} else {'LocalMachine'}
$view=if ($Arch -eq 'x64') {'Registry64'} else {'Registry32'}
$db=[Microsoft.Win32.RegistryKey]::OpenBaseKey($hive,$view)
$class="Software\Classes\CLSID\$clsid"
$tokens='Software\Microsoft\Speech\Voices\Tokens'
$flag="Installed-$Arch"
$other=if ($Arch -eq 'x64') {'Installed-x86'} else {'Installed-x64'}
if ($Sync -and ($Action -ne 'install' -or !$Config)) { throw 'Use -Sync with install -Config' }
function Assert-Owner($path) {
    $key=$db.OpenSubKey($path)
    if ($key) {
        try {
            if ($key.GetValue('SapiBridgeOwner') -ne $clsid) { throw "Unowned key $path" }
        } finally { $key.Dispose() }
    }
}
function Set-Values($path,$values) {
    $key=$db.CreateSubKey($path)
    try { foreach ($name in $values.Keys) { $key.SetValue($name,$values[$name]) } }
    finally { $key.Dispose() }
}
if ($Action -eq 'install') {
    $dll="$root\build\$Arch-$Mode\$Mode\SapiBridge.dll"
    if (Test-Path "$root\$Arch\SapiBridge.dll") { $dll="$root\$Arch\SapiBridge.dll" }
    $dll=(Resolve-Path -LiteralPath $dll).Path
    $voices=@([pscustomobject]@{id='test';name='SapiBridge Test';language='en-US';gender='Neutral'})
    if ($Config) {
        $Config=(Resolve-Path -LiteralPath $Config).Path
        & (Join-Path (Split-Path $dll) verify.exe) $Config
        if ($LASTEXITCODE) { throw "Configuration validation failed" }
        $data=Get-Content -Raw -Encoding UTF8 -LiteralPath $Config | ConvertFrom-Json
        if ($data.version -ne 1 -or !$data.voices) { throw 'Expected version 1 and voices' }
        $voices=$data.voices
    }
    Assert-Owner $class
    $seen=@{}
    foreach ($v in $voices) {
        if ($v.id -cnotmatch '^[a-z0-9][a-z0-9_-]{0,63}$' -or $seen[$v.id] -or !$v.name -or !$v.language -or
            ($Config -and ($v.id -eq 'test' -or !$v.model -or
                ($v.backend -ne 'managed' -and (!$v.voice -or $v.endpoint -notmatch '^https?://'))))) { throw 'Invalid or duplicate voice' }
        $seen[$v.id]=[cultureinfo]::GetCultureInfo($v.language).LCID.ToString('X')
        Assert-Owner "$tokens\SapiBridge-$($v.id)"
    }
    Set-Values $class @{SapiBridgeOwner=$clsid;''='SapiBridge'}
    Set-Values "$class\InprocServer32" @{''=$dll;ThreadingModel='Both'}
    foreach ($v in $voices) {
        $path="$tokens\SapiBridge-$($v.id)"
        Set-Values $path @{SapiBridgeOwner=$clsid;''=$v.name;CLSID=$clsid;VoiceId=$v.id;ConfigPath=$Config}
        Set-Values $path @{$flag=1}
        Set-Values "$path\Attributes" @{Name=$v.name;Language=$seen[$v.id];Gender=[string]$v.gender;Vendor='SapiBridge';Age='Adult'}
    }
    if (!$Sync) { return }
}
if ($Action -eq 'remove' -and !$Id) { throw 'Specify -Id' }
$folder=$db.OpenSubKey($tokens)
if ($folder) {
    foreach ($name in $folder.GetSubKeyNames()) {
        if ($name -notlike 'SapiBridge-*') { continue }
        $path="$tokens\$name"
        $key=$db.OpenSubKey($path)
        $owned=$key.GetValue('SapiBridgeOwner') -eq $clsid -and $key.GetValue($flag) -eq 1
        $shared=$key.GetValue($other) -eq 1
        $stale=$Sync -and $key.GetValue('ConfigPath') -eq $Config -and !$seen.ContainsKey($name.Substring(11))
        $description=$key.GetValue('')
        $key.Dispose()
        if (!$owned) { continue }
        if ($Action -eq 'list') { "$name  $description" }
        elseif ($Action -eq 'uninstall' -or $stale -or ($Action -eq 'remove' -and $name -eq "SapiBridge-$Id")) {
            if ($shared) {
                $key=$db.OpenSubKey($path,$true)
                try { $key.DeleteValue($flag) } finally { $key.Dispose() }
            } else { $db.DeleteSubKeyTree($path,$false) }
        }
    }
    $folder.Dispose()
}
if ($Action -eq 'uninstall') {
    Assert-Owner $class
    $db.DeleteSubKeyTree($class,$false)
}
