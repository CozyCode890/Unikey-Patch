# Prints the GitHub release notes for one patch version: a header naming the
# UniKey build it is based on, then that version's section of CHANGELOG.md.
#   pwsh scripts/release-notes.ps1 -Version 2.3.0 -OutFile notes.md
# Use -OutFile (written as UTF-8): piping through another pwsh process would
# re-encode the Vietnamese text with the console code page.
param(
    [Parameter(Mandatory)][string]$Version,
    [string]$OutFile
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$lines = Get-Content (Join-Path $root 'CHANGELOG.md') -Encoding utf8

# Section = from "## [X.Y.Z]" up to the next "## [" heading or the link list.
$start = -1
for ($i = 0; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match "^## \[$([regex]::Escape($Version))\]") { $start = $i + 1; break }
}
if ($start -lt 0) { throw "CHANGELOG.md has no section for $Version" }
$end = $lines.Count
for ($i = $start; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match '^## \[' -or $lines[$i] -match '^\[[^\]]+\]:\s') { $end = $i; break }
}
$body = ($lines[$start..($end - 1)] -join "`n").Trim()
if (-not $body) { throw "CHANGELOG.md section for $Version is empty" }

$notes = @"
**UniKey 4.6 RC2 (build 230919) của Phạm Kim Long** + bộ patch **Unikey-Patch v$Version**.
Số phiên bản là phiên bản của bộ patch; bản UniKey bên trong không đổi.

Giải nén, chạy ``UniKeyNT.exe`` (cần ``ukpatch.dll`` nằm cùng thư mục). Kiểm tra: ``.\UniKeyNT.exe --version | Out-String``.

$body
"@

if ($OutFile) {
    $path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutFile)
    [System.IO.File]::WriteAllText($path, $notes + "`n", [System.Text.UTF8Encoding]::new($false))
} else {
    $notes
}
