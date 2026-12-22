param([string]$Preset='x64-debug')
$ErrorActionPreference='Stop'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio Build Tools with Desktop development with C++' }
$cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if (!(Test-Path $cmake)) { $cmake='cmake.exe' }
Push-Location "$PSScriptRoot\.."
try {
    $version = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion
    $generator = @{'16'='Visual Studio 16 2019';'17'='Visual Studio 17 2022';'18'='Visual Studio 18 2026'}[$version.Split('.')[0]]
    & $cmake --preset $Preset -G $generator
    if ($LASTEXITCODE) { throw 'Configure failed' }
    & $cmake --build --preset $Preset
    if ($LASTEXITCODE) { throw 'Build failed' }
} finally { Pop-Location }
