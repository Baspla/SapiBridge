param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build="$root\build"
$wix="$build\wix314"
$zip="$build\wix.zip"
if (!(Test-Path $zip)) {
    Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip' -OutFile $zip
}
if ((Get-FileHash $zip).Hash -ne '6ac824e1642d6f7277d0ed7ea09411a508f6116ba6fae0aa5f2c7daa2ff43d31') { throw 'Unexpected WiX compiler checksum' }
Expand-Archive $zip $wix -Force
$stage=& "$PSScriptRoot\package.ps1" -Runtime -StageOnly
$files=@('SapiBridge.Host.exe','runtime.json','THIRD_PARTY.txt','SapiBridge Manager.exe','SapiBridge Cleanup.exe',
    'x64\SapiBridge.dll','x86\SapiBridge.dll')
foreach ($dir in 'licenses','runtime') {
    foreach ($item in Get-ChildItem "$stage\$dir" -File) {
        if ($item.Extension -in '.dll','.exe','.txt') { $files+="$dir\$($item.Name)" }
    }
}
$clsid='{B763DB86-45EA-47AC-9144-3791FA21AC60}'
$class="Software\Classes\CLSID\$clsid"
$xml='<Include xmlns="http://schemas.microsoft.com/wix/2006/wi">'
foreach ($bits in 32,64) {
    $win64=if ($bits -eq 64) {'yes'} else {'no'}
    $xml+=@"
<Property Id="MANUAL$bits">
  <RegistrySearch Id="Existing$bits" Root="HKLM" Key="$class\InprocServer32" Type="raw" Win64="$win64"/>
</Property>
"@
}
$xml+='<ComponentGroup Id="Assets">'
foreach ($file in $files) {
    $folder=Split-Path $file
    $dir=if ($folder) {"Dir_$folder"} else {'AppDir'}
    $id='File_'+($file -replace '[^a-zA-Z0-9_]','_')
    $source=[Security.SecurityElement]::Escape("$stage\$file")
    $shortcut=if ($file -eq 'SapiBridge Manager.exe') { '<Shortcut Id="ManagerMenu" Directory="ProgramMenuFolder" Name="SapiBridge Manager" Icon="Bridge.ico" Advertise="yes" WorkingDirectory="AppDir"/>' } else {''}
    $xml+=@"
<Component Directory="$dir" Id="$id" Guid="*" Win64="yes">
  <File Id="$id" Source="$source" KeyPath="yes">$shortcut</File>
</Component>
"@
}

foreach ($bits in 32,64) {
    $win64=if ($bits -eq 64) {'yes'} else {'no'}
    $arch=if ($bits -eq 64) {'x64'} else {'x86'}
    $xml+=@"
<Component Directory="TARGETDIR" Id="Class$bits" Guid="*" Win64="$win64">
  <RegistryKey Root="HKLM" Key="$class">
    <RegistryValue Type="string" Value="SapiBridge"/>
    <RegistryKey Key="InprocServer32">
      <RegistryValue Type="string" Value="[Dir_${arch}]SapiBridge.dll" KeyPath="yes"/>
      <RegistryValue Name="ThreadingModel" Type="string" Value="Both"/>
    </RegistryKey>
  </RegistryKey>
</Component>
"@
}
$xml+='</ComponentGroup></Include>'
$xml | Set-Content "$stage\assets.wxi" -Encoding UTF8
& "$wix\candle.exe" -nologo -arch x64 "-I$stage" "-dBrand=$root\src\bridge.ico" "-dNotice=$root\installer\Notice.rtf" -out "$stage\Setup.wixobj" "$root\installer\Setup.wxs"
if ($LASTEXITCODE) { throw 'WiX compilation failed' }
& "$wix\light.exe" -nologo -ext WixUIExtension -ext WixUtilExtension -out "$build\SapiBridge-Setup-x64.msi" "$stage\Setup.wixobj"
if ($LASTEXITCODE) { throw 'MSI linking failed' }
Copy-Item -LiteralPath "$build\SapiBridge-Setup-x64.msi" -Destination $root -Force
