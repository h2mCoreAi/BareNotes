$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent $PSScriptRoot
$outDir = Join-Path $root 'src\win'
$pngPath = Join-Path $outDir 'barenotes-icon.png'
$icoPath = Join-Path $outDir 'barenotes.ico'

function New-BareNotesBitmap([int]$size) {
  $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
  $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
  $g.Clear([System.Drawing.Color]::Transparent)

  $peach = [System.Drawing.Color]::FromArgb(255, 255, 203, 164)
  $peachDark = [System.Drawing.Color]::FromArgb(255, 232, 168, 122)
  $page = [System.Drawing.Color]::FromArgb(255, 255, 248, 240)
  $line = [System.Drawing.Color]::FromArgb(255, 214, 154, 118)
  $picture = [System.Drawing.Color]::FromArgb(255, 232, 176, 132)
  $pictureDark = [System.Drawing.Color]::FromArgb(255, 196, 124, 86)

  $pad = [Math]::Max(1, [int][Math]::Round($size * 0.06))
  $cover = New-Object System.Drawing.Rectangle $pad, $pad, ($size - 2 * $pad), ($size - 2 * $pad)
  $radius = [Math]::Max(2, [int][Math]::Round($size * 0.16))

  $path = New-Object System.Drawing.Drawing2D.GraphicsPath
  $d = $radius * 2
  $path.AddArc($cover.X, $cover.Y, $d, $d, 180, 90)
  $path.AddArc($cover.Right - $d, $cover.Y, $d, $d, 270, 90)
  $path.AddArc($cover.Right - $d, $cover.Bottom - $d, $d, $d, 0, 90)
  $path.AddArc($cover.X, $cover.Bottom - $d, $d, $d, 90, 90)
  $path.CloseFigure()

  $coverBrush = New-Object System.Drawing.SolidBrush $peach
  $g.FillPath($coverBrush, $path)

  $bindW = [Math]::Max(2, [int][Math]::Round($size * 0.14))
  $bind = New-Object System.Drawing.Rectangle $cover.X, $cover.Y, $bindW, $cover.Height
  $bindBrush = New-Object System.Drawing.SolidBrush $peachDark
  $g.SetClip($path)
  $g.FillRectangle($bindBrush, $bind)

  $hole = [Math]::Max(1, [int][Math]::Round($size * 0.045))
  $holeBrush = New-Object System.Drawing.SolidBrush $page
  $holeX = $cover.X + [int](($bindW - $hole) / 2)
  foreach ($t in @(0.28, 0.50, 0.72)) {
    $holeY = $cover.Y + [int]($cover.Height * $t) - [int]($hole / 2)
    $g.FillEllipse($holeBrush, $holeX, $holeY, $hole, $hole)
  }

  $pagePadX = $bindW + [Math]::Max(1, [int][Math]::Round($size * 0.06))
  $pagePadY = [Math]::Max(2, [int][Math]::Round($size * 0.12))
  $pageRect = New-Object System.Drawing.Rectangle (
    ($cover.X + $pagePadX),
    ($cover.Y + $pagePadY),
    ($cover.Width - $pagePadX - [Math]::Max(2, [int][Math]::Round($size * 0.08))),
    ($cover.Height - 2 * $pagePadY)
  )
  $pageBrush = New-Object System.Drawing.SolidBrush $page
  $g.FillRectangle($pageBrush, $pageRect)

  if ($size -ge 24) {
    $linePen = New-Object System.Drawing.Pen $line, ([Math]::Max(1, $size / 64.0))
    $lineLeft = $pageRect.X + [Math]::Max(1, [int]($pageRect.Width * 0.12))
    $lineRight = $pageRect.Right - [Math]::Max(1, [int]($pageRect.Width * 0.12))
    foreach ($t in @(0.22, 0.38, 0.54)) {
      $y = $pageRect.Y + [int]($pageRect.Height * $t)
      $g.DrawLine($linePen, $lineLeft, $y, $lineRight, $y)
    }
    $linePen.Dispose()

    $picW = [Math]::Max(4, [int]($pageRect.Width * 0.34))
    $picH = [Math]::Max(3, [int]($pageRect.Height * 0.24))
    $picX = $pageRect.Right - $picW - [Math]::Max(1, [int]($pageRect.Width * 0.10))
    $picY = $pageRect.Bottom - $picH - [Math]::Max(1, [int]($pageRect.Height * 0.10))
    $picBrush = New-Object System.Drawing.SolidBrush $picture
    $g.FillRectangle($picBrush, $picX, $picY, $picW, $picH)
    $hill = New-Object System.Drawing.Drawing2D.GraphicsPath
    $hill.AddPolygon(@(
      (New-Object System.Drawing.Point $picX, ($picY + $picH)),
      (New-Object System.Drawing.Point ($picX + [int]($picW * 0.38)), ($picY + [int]($picH * 0.42))),
      (New-Object System.Drawing.Point ($picX + [int]($picW * 0.62)), ($picY + [int]($picH * 0.70))),
      (New-Object System.Drawing.Point ($picX + $picW), ($picY + [int]($picH * 0.30))),
      (New-Object System.Drawing.Point ($picX + $picW), ($picY + $picH))
    ))
    $hillBrush = New-Object System.Drawing.SolidBrush $pictureDark
    $g.FillPath($hillBrush, $hill)
    $hillBrush.Dispose()
    $hill.Dispose()
    $picBrush.Dispose()
  } elseif ($size -ge 16) {
    $linePen = New-Object System.Drawing.Pen $line, 1
    $y1 = $pageRect.Y + [int]($pageRect.Height * 0.35)
    $y2 = $pageRect.Y + [int]($pageRect.Height * 0.58)
    $g.DrawLine($linePen, $pageRect.X + 1, $y1, $pageRect.Right - 2, $y1)
    $g.DrawLine($linePen, $pageRect.X + 1, $y2, $pageRect.Right - 2, $y2)
    $linePen.Dispose()
  }

  $g.ResetClip()
  $coverBrush.Dispose()
  $bindBrush.Dispose()
  $holeBrush.Dispose()
  $pageBrush.Dispose()
  $path.Dispose()
  $g.Dispose()
  return $bmp
}

function Get-PngBytes([System.Drawing.Bitmap]$bmp) {
  $ms = New-Object System.IO.MemoryStream
  $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
  return $ms.ToArray()
}

$sizes = @(16, 32, 48, 256)
$images = @()
foreach ($size in $sizes) {
  $bmp = New-BareNotesBitmap $size
  $images += [pscustomobject]@{ Size = $size; Png = (Get-PngBytes $bmp); Bitmap = $bmp }
}

$preview = $images | Where-Object { $_.Size -eq 256 } | Select-Object -First 1
$preview.Bitmap.Save($pngPath, [System.Drawing.Imaging.ImageFormat]::Png)

$ms = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $ms
$bw.Write([uint16]0)
$bw.Write([uint16]1)
$bw.Write([uint16]$images.Count)
$offset = 6 + (16 * $images.Count)
foreach ($image in $images) {
  $dim = if ($image.Size -ge 256) { 0 } else { [byte]$image.Size }
  $bw.Write([byte]$dim)
  $bw.Write([byte]$dim)
  $bw.Write([byte]0)
  $bw.Write([byte]0)
  $bw.Write([uint16]1)
  $bw.Write([uint16]32)
  $bw.Write([uint32]$image.Png.Length)
  $bw.Write([uint32]$offset)
  $offset += $image.Png.Length
}
$bw.Flush()
foreach ($image in $images) {
  $ms.Write($image.Png, 0, $image.Png.Length)
}
[System.IO.File]::WriteAllBytes($icoPath, $ms.ToArray())
$bw.Dispose()
$ms.Dispose()
foreach ($image in $images) { $image.Bitmap.Dispose() }

Write-Host "Wrote $pngPath"
Write-Host "Wrote $icoPath"
