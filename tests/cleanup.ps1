$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$exe="$root\build\x64-release\Release\check_cleanup.exe"
$id="DisposableCleanupTest-$([guid]::NewGuid())"
$path="Software\Microsoft\Speech\Voices\Tokens\$id"
$db=[Microsoft.Win32.Registry]::CurrentUser
if ($db.OpenSubKey($path)) { throw 'Existing fixture' }
try {
    $key=$db.CreateSubKey($path)
    $key.SetValue('','Temporary cleanup test')
    $key.SetValue('CLSID',([guid]::NewGuid()).ToString('B'))
    $key.Dispose()
    $attr=$db.CreateSubKey("$path\Attributes")
    $attr.SetValue('Vendor','Disposable test vendor')
    $attr.Dispose()
    $result=& $exe $id
    if ($LASTEXITCODE -or $db.OpenSubKey($path)) { throw 'Test removal failed' }
    $backup=($result | Where-Object { $_ -like 'Backup=*' }).Substring(7)
    if (!(Test-Path -LiteralPath $backup)) { throw 'Backup missing' }
    $text=Get-Content -Raw -LiteralPath $backup -Encoding Unicode
    foreach ($line in ($text -split '\r?\n')) {
        if ($line.StartsWith('[') -and $line -notin @("[HKEY_CURRENT_USER\$path]","[HKEY_CURRENT_USER\$path\Attributes]")) { throw 'Unexpected backup key' }
    }
    & "$env:SystemRoot\System32\reg.exe" import $backup /reg:64
    if ($LASTEXITCODE -or $db.OpenSubKey("$path\Attributes").GetValue('Vendor') -ne 'Disposable test vendor') { throw 'Restore failed' }
    "Test removal and restore passed. Test backup: $backup"
} finally {
    $db.DeleteSubKeyTree($path,$false)
}
