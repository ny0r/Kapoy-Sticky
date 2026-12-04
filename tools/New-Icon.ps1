$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore,PresentationFramework,WindowsBase
$root = Split-Path $PSScriptRoot -Parent
[xml]$svg = Get-Content (Join-Path $root 'assets/kapoy.svg') -Raw
function Brush($hex) { [System.Windows.Media.BrushConverter]::new().ConvertFromString($hex) }
function Num($s) { [double]::Parse($s,[Globalization.CultureInfo]::InvariantCulture) }
$images = @()
foreach ($size in @(16,20,24,32,40,48,64,128,256)) {
  $v = [System.Windows.Media.DrawingVisual]::new()
  $dc = $v.RenderOpen()
  $dc.PushTransform([System.Windows.Media.ScaleTransform]::new(($size/100.0),($size/100.0)))
  foreach ($e in $svg.DocumentElement.ChildNodes) {
    if ($e.NodeType -ne 'Element') { continue }
    $fill = if ($e.fill -and $e.fill -ne 'none') { Brush $e.fill } else { $null }
    $pen = if ($e.stroke) { [System.Windows.Media.Pen]::new((Brush $e.stroke),(Num $e.'stroke-width')) } else { $null }
    if ($pen) { $pen.LineJoin='Round'; $pen.StartLineCap='Round'; $pen.EndLineCap='Round' }
    switch ($e.LocalName) {
      rect { $dc.DrawRoundedRectangle($fill,$pen,[Windows.Rect]::new((Num $e.x),(Num $e.y),(Num $e.width),(Num $e.height)),(Num $e.rx),(Num $e.rx)) }
      path { $dc.DrawGeometry($fill,$pen,[Windows.Media.Geometry]::Parse($e.d)) }
      circle { $dc.DrawEllipse($fill,$pen,[Windows.Point]::new((Num $e.cx),(Num $e.cy)),(Num $e.r),(Num $e.r)) }
      ellipse { $dc.DrawEllipse($fill,$pen,[Windows.Point]::new((Num $e.cx),(Num $e.cy)),(Num $e.rx),(Num $e.ry)) }
    }
  }
  $dc.Pop();$dc.Close()
  $bitmap = [Windows.Media.Imaging.RenderTargetBitmap]::new($size,$size,96,96,[Windows.Media.PixelFormats]::Pbgra32)
  $bitmap.Render($v)
  $encoder = [Windows.Media.Imaging.PngBitmapEncoder]::new()
  $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
  $stream = [IO.MemoryStream]::new();$encoder.Save($stream)
  $images += ,@($size,$stream.ToArray());$stream.Dispose()
}
$output = Join-Path $root 'assets/kapoy.ico'
$writer = [IO.BinaryWriter]::new([IO.File]::Create($output))
try {
  $writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]$images.Count)
  $offset = 6 + 16*$images.Count
  foreach ($entry in $images) {
    $dim = [byte]($entry[0] % 256)
    $writer.Write($dim);$writer.Write($dim);$writer.Write([byte]0);$writer.Write([byte]0)
    $writer.Write([uint16]1);$writer.Write([uint16]32);$writer.Write([uint32]$entry[1].Length);$writer.Write([uint32]$offset)
    $offset += $entry[1].Length
  }
  foreach ($entry in $images) { $writer.Write([byte[]]$entry[1]) }
} finally { $writer.Dispose() }
Write-Host "Generated $output with $($images.Count) resolutions"
