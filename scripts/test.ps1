param([ValidateSet('x64','x86')]$Arch='x64',[ValidateSet('Debug','Release')]$Mode='Debug',[switch]$HostedRunner)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$bin="$root\build\$Arch-$Mode\$Mode"
$manage="$PSScriptRoot\voices.ps1"
$scope='User'
$hive='HKEY_CURRENT_USER'
if ($HostedRunner) {
    # Elevated hosted runners cannot reliably activate per-user SAPI engines.
    if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'Requires a disposable GitHub-hosted runner' }
    $scope='Machine'
    $hive='HKEY_LOCAL_MACHINE'
}
$options=@{Arch=$Arch;Mode=$Mode;Scope=$scope}
if (& $manage list @options) { throw 'Use a clean SapiBridge installation for tests.' }
if (Test-Path "Registry::$hive\Software\Classes\CLSID\{B763DB86-45EA-47AC-9144-3791FA21AC60}") { throw 'Existing SapiBridge class' }
if (Test-Path "Registry::$hive\Software\Microsoft\Speech\Voices\Tokens\SapiBridge-*") { throw 'Existing SapiBridge tokens' }
& "$bin\check_transfer.exe"
if ($LASTEXITCODE) { throw 'Large PCM frame transfer failed' }
& "$bin\verify.exe"
if ($LASTEXITCODE) { throw 'Lifetime failed' }
$dir="$root\build\mock-$Arch"
New-Item -ItemType Directory -Force $dir | Out-Null
$listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
$listener.Start()
$port=$listener.LocalEndpoint.Port
$prefix="$hive\SOFTWARE\Microsoft\Speech\Voices\Tokens\SapiBridge-"
function Start-Render($id,$name,$text='Hello',$extra='') {
    $file="$dir\$name.wav"
    $p=Start-Process "$bin\host.exe" -ArgumentList """$prefix$id"" ""$file"" ""$text"" $extra" -WindowStyle Hidden -RedirectStandardOutput "$file.log" -PassThru
    $p | Add-Member NoteProperty RenderFile $file
    return $p
}
function Confirm-Exit($p,$fail=$false,$timeoutMs=4000) {
    if (!$p.WaitForExit($timeoutMs)) { $p.Kill(); throw "Host hung rendering $($p.RenderFile)" }
    $expected=if ($fail) { 1 } else { 0 }
    if ($p.ExitCode -ne $expected) {
        $detail=Get-Content -Raw -LiteralPath "$($p.RenderFile).log"
        throw "Unexpected host exit $($p.ExitCode) rendering $($p.RenderFile). $detail"
    }
}
function Send-Response($kind) {
    if (!$listener.Server.Poll(4000000,[Net.Sockets.SelectMode]::SelectRead)) { throw "No request for $kind" }
    $client=$listener.AcceptTcpClient()
    try {
        $client.ReceiveTimeout=3000
        $stream=$client.GetStream()
        $header=''
        while (!$header.EndsWith("`r`n`r`n")) {
            $b=$stream.ReadByte()
            if ($b -lt 0 -or $header.Length -gt 16384) { throw 'Bad request' }
            $header+=[char]$b
        }
        if ($header -notmatch 'Content-Length: (\d+)') { throw 'No length' }
        $bytes=[byte[]]::new([int]$Matches[1])
        for ($i=0;$i -lt $bytes.Length;) {
            $n=$stream.Read($bytes,$i,$bytes.Length-$i)
            if (!$n) { throw 'Short request' }
            $i+=$n
        }
        $body=[Text.Encoding]::UTF8.GetString($bytes) | ConvertFrom-Json
        if ($body.seed -ne 42 -or $body.PSObject.Properties['speed'] -or !$body.input) { throw 'Unexpected parameters' }
        if ($kind -eq 'cancel') { Confirm-Exit $script:proc; return }
        $status=if ($kind -eq 'error') {'400 Bad Request'} else {'200 OK'}
        $payload=[byte[]](1,2,3,4,5,6,7,8)
        if ($kind -in 'wav','wrongformat') {
            # Odd-sized JUNK chunk with pad, followed by canonical PCM fmt and data.
            $payload=[byte[]]([Text.Encoding]::ASCII.GetBytes('RIFF')+(54,0,0,0)+
              [Text.Encoding]::ASCII.GetBytes('WAVEJUNK')+(1,0,0,0,99,0)+
              [Text.Encoding]::ASCII.GetBytes('fmt ')+(16,0,0,0,1,0,1,0,192,93,0,0,128,187,0,0,2,0,16,0)+
              [Text.Encoding]::ASCII.GetBytes('data')+(8,0,0,0)+$payload)
        }
        if ($kind -eq 'odd') { $payload=[byte[]](1,2,3) }
        $headers=[Text.Encoding]::ASCII.GetBytes("HTTP/1.1 $status`r`nContent-Type: application/octet-stream`r`nContent-Length: $($payload.Length)`r`nConnection: close`r`n`r`n")
        $stream.Write($headers,0,$headers.Length)
        if ($kind -eq 'error') { return }
        $stream.Write($payload,0,3)
        if ($kind -eq 'stall') { Confirm-Exit $script:proc; return }
        Start-Sleep -Milliseconds 30
        if ($payload.Length -gt 3) { $stream.Write($payload,3,$payload.Length-3) }
        return $body.input
    } finally { $client.Dispose() }
}
try {
    & $manage install @options
    Confirm-Exit (Start-Render test tone)
    $tone=[IO.File]::ReadAllBytes("$dir\tone.wav")
    if ($tone.Length -lt 19244 -or !($tone[100..200] -gt 0)) { throw 'No tone' }
    & $manage remove -Id test @options
    $config=Get-Content "$root\config\voices.example.json" -Raw | ConvertFrom-Json
    $file="$dir\mock.json"
    foreach ($v in $config.voices) { $v.endpoint="http://127.0.0.1:$port/v1/audio/speech" }
    $config | ConvertTo-Json -Depth 10 | Set-Content $file -Encoding UTF8
    & $manage install -Config $file @options
    & $manage install -Config $file @options
    if (@(& $manage list @options).Count -ne 2) { throw 'Registration failed' }
    $id='qwen3-ryan'
    $de='Gr'+[char]252+[char]223+'e aus K'+[char]246+'ln!'
    $p1=Start-Render $id pcm $de
    $p2=Start-Render $id concurrent $de
    foreach ($p in @($p1,$p2)) {
        if ((Send-Response pcm) -cne $de) { throw 'Unicode mismatch' }
    }
    Confirm-Exit $p1
    Confirm-Exit $p2
    $proc=Start-Render qwen3-serena-de wav
    Send-Response wav | Out-Null
    Confirm-Exit $proc
    foreach ($name in 'pcm','wav') {
        $bytes=[IO.File]::ReadAllBytes("$dir\$name.wav")
        if ($bytes.Length -ne 54 -or ($bytes[-8..-1] -join ',') -ne '1,2,3,4,5,6,7,8') { throw "Sample mismatch $name $($bytes.Length)" }
    }
    Confirm-Exit (Start-Render $id empty '')
    $proc=Start-Render $id long ('x'*2500)
    $inputText=(Send-Response pcm)+(Send-Response pcm)
    Confirm-Exit $proc
    if ($inputText.Length -ne 2500) { throw 'Long input lost' }
    foreach ($kind in 'error','odd','malformed','wrongformat') {
        $target=if ($kind -eq 'malformed') {'qwen3-serena-de'} else {$id}
        $proc=Start-Render $target $kind
        Send-Response $kind | Out-Null
        Confirm-Exit $proc $true
    }
    $proc=Start-Render $id cancel Hello purge
    Send-Response cancel
    $proc=Start-Render $id stall Hello purge
    Send-Response stall
    $listener.Stop()
    # Allow for the connection timeout and process startup on a busy machine.
    Confirm-Exit (Start-Render $id offline) $true -timeoutMs 10000
    $config.voices=@($config.voices[0])
    $config | ConvertTo-Json -Depth 10 | Set-Content $file -Encoding UTF8
    & $manage install -Config $file -Sync @options
    if (@(& $manage list @options).Count -ne 1) { throw 'Sync failed' }
    $config.voices[0].audio.channels=2
    $config | ConvertTo-Json -Depth 10 | Set-Content $file -Encoding UTF8
    & "$bin\verify.exe" $file
    if (!$LASTEXITCODE) { throw 'Invalid configuration accepted' }
} finally {
    $listener.Stop()
    & $manage uninstall @options
}
if (& $manage list @options) { throw 'Cleanup failed' }
"Passed $Arch $Mode"
