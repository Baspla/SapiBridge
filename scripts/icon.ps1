Add-Type -AssemblyName System.Drawing
$w=[IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\..\src\bridge.ico"))
$sizes=16,20,24,32,40,48,64,128,256
$w.Write([int16]0); $w.Write([int16]1); $w.Write([int16]$sizes.Count)
$offset=6+16*$sizes.Count
$images=foreach($n in $sizes){
    $b=[Drawing.Bitmap]::new($n,$n)
    $g=[Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode='AntiAlias'
    $g.ScaleTransform($n/128,$n/128)
    $p=[Drawing.Drawing2D.GraphicsPath]::new()
    $p.AddArc(2,2,56,56,180,90); $p.AddArc(70,2,56,56,270,90)
    $p.AddArc(70,70,56,56,0,90); $p.AddArc(2,70,56,56,90,90); $p.CloseFigure()
    $brush=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Rectangle]::new(0,0,128,128),[Drawing.Color]::FromArgb(24,60,158),[Drawing.Color]::FromArgb(0,174,157),45)
    $g.FillPath($brush,$p)
    $pen=[Drawing.Pen]::new([Drawing.Color]::White,10)
    $pen.StartCap=$pen.EndCap='Round'
    foreach($i in -2..2){
        $x=64+18*$i
        $g.DrawLine($pen,$x,(27+7*$i*$i),$x,(64+6*$i*$i))
    }
    $pen.Color=[Drawing.Color]::FromArgb(139,255,234)
    $g.DrawBezier($pen,48,96,55,78,73,78,80,96)
    $ms=[IO.MemoryStream]::new()
    $b.Save($ms,[Drawing.Imaging.ImageFormat]::Png)
    $w.Write([byte]($n%256));$w.Write([byte]($n%256));$w.Write([int16]0)
    $w.Write([int16]1);$w.Write([int16]32);$w.Write([int]$ms.Length);$w.Write([int]$offset)
    $offset+=$ms.Length
    ,$ms.ToArray()
    foreach($obj in $ms,$pen,$brush,$p,$g,$b){$obj.Dispose()}
}
foreach($image in $images){$w.Write([byte[]]$image)}
$w.Dispose()
