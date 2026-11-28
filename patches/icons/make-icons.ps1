# Generates Fluent/Win11-style V and E tray icons as multi-size .ico files.
param(
  [Parameter(Mandatory=$true)][string]$OutDir
)
Add-Type -AssemblyName System.Drawing

if (-not (Test-Path $OutDir)) { New-Item -ItemType Directory -Path $OutDir | Out-Null }

$SS = 16   # supersample factor relative to final size

function New-GlyphBitmap {
  param(
    [int]$Size,
    [string]$Letter,                 # 'V' or 'E'
    [string]$Style,                  # 'outline' | 'solid' | 'glyph'
    [System.Drawing.Color]$Fg,
    [System.Drawing.Color]$Bg        # used by 'solid'
  )
  $S = $Size * $SS
  $bmp = [System.Drawing.Bitmap]::new([int]$S, [int]$S, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
  $g.Clear([System.Drawing.Color]::Transparent)

  $u = { param($v) [single]($v * $S) }

  # --- rounded square frame ---
  $inset = 0.07
  $r = 0.24
  $x0 = & $u $inset; $x1 = & $u (1 - $inset)
  $w = $x1 - $x0
  $rad = & $u $r
  $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
  $d = $rad * 2
  $path.AddArc($x0, $x0, $d, $d, 180, 90)
  $path.AddArc(($x0 + $w - $d), $x0, $d, $d, 270, 90)
  $path.AddArc(($x0 + $w - $d), ($x0 + $w - $d), $d, $d, 0, 90)
  $path.AddArc($x0, ($x0 + $w - $d), $d, $d, 90, 90)
  $path.CloseFigure()

  if ($Style -eq 'solid') {
    $br = [System.Drawing.SolidBrush]::new($Fg)
    $g.FillPath($br, $path)
    $br.Dispose()
    $glyphColor = $Bg
  } elseif ($Style -eq 'outline') {
    $pen = [System.Drawing.Pen]::new($Fg, (& $u 0.075))
    $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($pen, $path)
    $pen.Dispose()
    $glyphColor = $Fg
  } else {
    $glyphColor = $Fg
  }
  $path.Dispose()

  # --- letter, drawn as stroked geometry (uniform weight, crisp at 16px) ---
  if ($Style -eq 'glyph') { $sw = 0.13; $t = 0.17; $b = 0.83; $l = 0.20; $rr = 0.80 }
  else                    { $sw = 0.085; $t = 0.32; $b = 0.68; $l = 0.31; $rr = 0.69 }

  $pen = [System.Drawing.Pen]::new($glyphColor, (& $u $sw))
  $pen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
  $pen.EndCap   = [System.Drawing.Drawing2D.LineCap]::Round
  $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round

  if ($Letter -eq 'V') {
    $pts = [System.Drawing.PointF[]]@(
      [System.Drawing.PointF]::new((& $u $l),  (& $u $t)),
      [System.Drawing.PointF]::new((& $u 0.5), (& $u $b)),
      [System.Drawing.PointF]::new((& $u $rr), (& $u $t))
    )
    $g.DrawLines($pen, $pts)
  } else {
    $mid = ($t + $b) / 2
    $g.DrawLine($pen, (& $u $l), (& $u $t), (& $u $l), (& $u $b))          # stem
    $g.DrawLine($pen, (& $u $l), (& $u $t), (& $u $rr), (& $u $t))         # top arm
    $g.DrawLine($pen, (& $u $l), (& $u $mid), (& $u ($rr - 0.06)), (& $u $mid)) # middle arm
    $g.DrawLine($pen, (& $u $l), (& $u $b), (& $u $rr), (& $u $b))         # bottom arm
  }
  $pen.Dispose()
  $g.Dispose()

  # downsample
  $out = [System.Drawing.Bitmap]::new([int]$Size, [int]$Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g2 = [System.Drawing.Graphics]::FromImage($out)
  $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $g2.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
  $g2.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
  $g2.DrawImage($bmp, [System.Drawing.Rectangle]::new(0, 0, [int]$Size, [int]$Size))
  $g2.Dispose(); $bmp.Dispose()
  return $out
}

function Save-Ico {
  param([System.Drawing.Bitmap[]]$Bitmaps, [string]$Path)
  $pngs = @()
  foreach ($b in $Bitmaps) {
    $ms = [System.IO.MemoryStream]::new()
    $b.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngs += ,@{ w = $b.Width; h = $b.Height; data = $ms.ToArray() }
    $ms.Dispose()
  }
  $out = [System.IO.MemoryStream]::new()
  $bw = [System.IO.BinaryWriter]::new($out)
  $bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$pngs.Count)
  $off = 6 + 16 * $pngs.Count
  foreach ($p in $pngs) {
    $bw.Write([byte]($(if ($p.w -ge 256) { 0 } else { $p.w })))
    $bw.Write([byte]($(if ($p.h -ge 256) { 0 } else { $p.h })))
    $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$p.data.Length)
    $bw.Write([uint32]$off)
    $off += $p.data.Length
  }
  foreach ($p in $pngs) { $bw.Write($p.data) }
  $bw.Flush()
  [System.IO.File]::WriteAllBytes($Path, $out.ToArray())
  $bw.Dispose()
}

$sizes = @(16, 20, 24, 32, 48, 64, 128, 256)

$variants = @(
  @{ name = 'A-outline-light'; style = 'outline'; v = [System.Drawing.Color]::FromArgb(255, 240, 240, 240); e = [System.Drawing.Color]::FromArgb(255, 240, 240, 240) }
  @{ name = 'B-solid-light';   style = 'solid';   v = [System.Drawing.Color]::FromArgb(255, 240, 240, 240); e = [System.Drawing.Color]::FromArgb(255, 240, 240, 240) }
  @{ name = 'C-glyph-light';   style = 'glyph';   v = [System.Drawing.Color]::FromArgb(255, 240, 240, 240); e = [System.Drawing.Color]::FromArgb(255, 240, 240, 240) }
  @{ name = 'D-outline-accent'; style = 'outline'; v = [System.Drawing.Color]::FromArgb(255, 236, 102, 90); e = [System.Drawing.Color]::FromArgb(255, 110, 170, 240) }
)

foreach ($va in $variants) {
  foreach ($letter in @('V', 'E')) {
    $col = if ($letter -eq 'V') { $va.v } else { $va.e }
    $bgCol = [System.Drawing.Color]::FromArgb(255, 24, 24, 24)
    $bmps = @()
    foreach ($s in $sizes) { $bmps += (New-GlyphBitmap -Size $s -Letter $letter -Style $va.style -Fg $col -Bg $bgCol) }
    $p = Join-Path $OutDir ("{0}_{1}.ico" -f $va.name, $letter)
    Save-Ico -Bitmaps $bmps -Path $p
    foreach ($b in $bmps) { $b.Dispose() }
    Write-Output "wrote $p"
  }
}
