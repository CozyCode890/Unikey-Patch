# Replaces UniKey's tray icon groups 129 (V) and 130 (E) in a COPY of the exe.
param(
  [Parameter(Mandatory=$true)][string]$SourceExe,
  [Parameter(Mandatory=$true)][string]$TargetExe,
  [Parameter(Mandatory=$true)][string]$IcoV,
  [Parameter(Mandatory=$true)][string]$IcoE
)
Add-Type -AssemblyName System.Drawing

$sig = @'
using System;
using System.Runtime.InteropServices;
public static class ResUpd {
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern IntPtr BeginUpdateResourceW(string pFileName, bool bDeleteExistingResources);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool UpdateResourceW(IntPtr hUpdate, IntPtr lpType, IntPtr lpName, ushort wLanguage, byte[] lpData, uint cb);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool EndUpdateResourceW(IntPtr hUpdate, bool fDiscard);
}
'@
Add-Type -TypeDefinition $sig -Language CSharp

# ---- read an .ico file into [{w,h,bitmap}] ----
function Read-Ico {
  param([string]$Path)
  $d = [System.IO.File]::ReadAllBytes($Path)
  $count = [BitConverter]::ToUInt16($d, 4)
  $list = @()
  for ($i = 0; $i -lt $count; $i++) {
    $o = 6 + $i * 16
    $len = [BitConverter]::ToUInt32($d, $o + 8)
    $off = [BitConverter]::ToUInt32($d, $o + 12)
    $sub = New-Object byte[] $len
    [Array]::Copy($d, $off, $sub, 0, $len)
    $ms = [System.IO.MemoryStream]::new($sub)
    $img = [System.Drawing.Image]::FromStream($ms)
    $bm = [System.Drawing.Bitmap]::new($img)
    $img.Dispose(); $ms.Dispose()
    $list += ,@{ w = $bm.Width; h = $bm.Height; bmp = $bm }
  }
  return $list
}

# ---- Bitmap -> RT_ICON payload (BITMAPINFOHEADER + BGRA bottom-up + AND mask) ----
function To-IconDib {
  param([System.Drawing.Bitmap]$Bmp)
  $w = $Bmp.Width; $h = $Bmp.Height
  $xorSize = $w * $h * 4
  $maskRow = [math]::Ceiling($w / 32.0) * 4
  $andSize = $maskRow * $h
  $buf = New-Object byte[] (40 + $xorSize + $andSize)

  # BITMAPINFOHEADER
  [Array]::Copy([BitConverter]::GetBytes([uint32]40), 0, $buf, 0, 4)
  [Array]::Copy([BitConverter]::GetBytes([int32]$w), 0, $buf, 4, 4)
  [Array]::Copy([BitConverter]::GetBytes([int32]($h * 2)), 0, $buf, 8, 4)
  [Array]::Copy([BitConverter]::GetBytes([uint16]1), 0, $buf, 12, 2)
  [Array]::Copy([BitConverter]::GetBytes([uint16]32), 0, $buf, 14, 2)
  [Array]::Copy([BitConverter]::GetBytes([uint32]0), 0, $buf, 16, 4)   # BI_RGB
  [Array]::Copy([BitConverter]::GetBytes([uint32]($xorSize + $andSize)), 0, $buf, 20, 4)

  $rect = [System.Drawing.Rectangle]::new(0, 0, $w, $h)
  $bd = $Bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  try {
    $stride = $bd.Stride
    $row = New-Object byte[] $stride
    for ($y = 0; $y -lt $h; $y++) {
      $src = [IntPtr]::Add($bd.Scan0, $y * $stride)
      [System.Runtime.InteropServices.Marshal]::Copy($src, $row, 0, $stride)
      $dstY = $h - 1 - $y                      # bottom-up
      $dstOff = 40 + $dstY * $w * 4
      [Array]::Copy($row, 0, $buf, $dstOff, $w * 4)
    }
  } finally { $Bmp.UnlockBits($bd) }
  # AND mask left all-zero (opaque); 32bpp alpha drives transparency
  return $buf
}

# ---- build RT_GROUP_ICON payload ----
function To-GroupIcon {
  param($Entries)   # [{w,h,id,size}]
  $buf = New-Object byte[] (6 + 14 * $Entries.Count)
  [Array]::Copy([BitConverter]::GetBytes([uint16]0), 0, $buf, 0, 2)
  [Array]::Copy([BitConverter]::GetBytes([uint16]1), 0, $buf, 2, 2)
  [Array]::Copy([BitConverter]::GetBytes([uint16]$Entries.Count), 0, $buf, 4, 2)
  $i = 0
  foreach ($e in $Entries) {
    $o = 6 + $i * 14
    $buf[$o]     = [byte]($(if ($e.w -ge 256) { 0 } else { $e.w }))
    $buf[$o + 1] = [byte]($(if ($e.h -ge 256) { 0 } else { $e.h }))
    $buf[$o + 2] = 0; $buf[$o + 3] = 0
    [Array]::Copy([BitConverter]::GetBytes([uint16]1), 0, $buf, $o + 4, 2)
    [Array]::Copy([BitConverter]::GetBytes([uint16]32), 0, $buf, $o + 6, 2)
    [Array]::Copy([BitConverter]::GetBytes([uint32]$e.size), 0, $buf, $o + 8, 4)
    [Array]::Copy([BitConverter]::GetBytes([uint16]$e.id), 0, $buf, $o + 12, 2)
    $i++
  }
  return $buf
}

Copy-Item -Path $SourceExe -Destination $TargetExe -Force

$RT_ICON = 3
$RT_GROUP_ICON = 14
$LANG = 0x0409   # UniKey's icon resources are stored under en-US

$h = [ResUpd]::BeginUpdateResourceW($TargetExe, $false)
if ($h -eq [IntPtr]::Zero) { throw "BeginUpdateResource failed: $([ComponentModel.Win32Exception]::new([Runtime.InteropServices.Marshal]::GetLastWin32Error()).Message)" }

$plan = @(
  @{ group = 129; ico = $IcoV; baseId = 201 },
  @{ group = 130; ico = $IcoE; baseId = 211 }
)

foreach ($p in $plan) {
  $frames = Read-Ico -Path $p.ico
  $entries = @()
  $id = $p.baseId
  foreach ($f in $frames) {
    if ($f.w -gt 128) { $f.bmp.Dispose(); continue }   # skip 256 (keep the exe small, tray never needs it)
    $dib = To-IconDib -Bmp $f.bmp
    if (-not [ResUpd]::UpdateResourceW($h, [IntPtr]$RT_ICON, [IntPtr]$id, [uint16]$LANG, $dib, [uint32]$dib.Length)) {
      throw "UpdateResource RT_ICON $id failed"
    }
    $entries += @{ w = $f.w; h = $f.h; id = $id; size = $dib.Length }
    $f.bmp.Dispose()
    $id++
  }
  $grp = To-GroupIcon -Entries $entries
  if (-not [ResUpd]::UpdateResourceW($h, [IntPtr]$RT_GROUP_ICON, [IntPtr]$p.group, [uint16]$LANG, $grp, [uint32]$grp.Length)) {
    throw "UpdateResource RT_GROUP_ICON $($p.group) failed"
  }
  Write-Output ("group {0}: {1} frames -> ids {2}..{3}" -f $p.group, $entries.Count, $p.baseId, ($id - 1))
}

# drop the old orphaned icon images (ids 5..12)
foreach ($old in 5..12) {
  [void][ResUpd]::UpdateResourceW($h, [IntPtr]$RT_ICON, [IntPtr]$old, [uint16]$LANG, $null, 0)
}

if (-not [ResUpd]::EndUpdateResourceW($h, $false)) { throw "EndUpdateResource failed" }
Write-Output "patched -> $TargetExe"
