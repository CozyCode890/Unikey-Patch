[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',

    [switch]$Clean,

    [switch]$Install
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RepoRoot 'build'
$BinDir   = Join-Path $RepoRoot 'bin'
$UkAppsExe = Join-Path $BinDir 'ukapps.exe'

# Ensure required CLI tool is available on PATH, adding fallback directory for this session if needed.
function Ensure-Tool {
    param(
        [Parameter(Mandatory)]
        [string]$Name,

        [Parameter(Mandatory)]
        [string]$FallbackDir
    )

    if (Get-Command $Name -ErrorAction SilentlyContinue) {
        return
    }

    if (Test-Path $FallbackDir) {
        $pathEntries = $env:Path -split ';'
        if ($pathEntries -notcontains $FallbackDir) {
            $env:Path = "$FallbackDir;$env:Path"
        }
    }

    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "Required tool '$Name' was not found. Install the toolchain via: scoop install mingw cmake ninja"
    }
}

$mingwBin  = Join-Path $env:USERPROFILE 'scoop\apps\mingw\current\bin'
$scoopShims = Join-Path $env:USERPROFILE 'scoop\shims'

Ensure-Tool -Name 'g++'   -FallbackDir $mingwBin
Ensure-Tool -Name 'cmake' -FallbackDir $scoopShims
Ensure-Tool -Name 'ninja' -FallbackDir $scoopShims

# Remove previous build directory when -Clean is specified.
if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Path $BuildDir -Recurse -Force
}

# Configure and build with CMake + Ninja.
& cmake -S $RepoRoot -B $BuildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config"
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed with exit code $LASTEXITCODE."
}

& cmake --build $BuildDir
if ($LASTEXITCODE -ne 0) {
    throw "CMake build failed with exit code $LASTEXITCODE."
}

if ($Install) {
    # Stop running ukapps.exe from <root>\bin before overwriting binaries.
    $wasRunning = $false
    $expectedPath = [System.IO.Path]::GetFullPath($UkAppsExe)
    $runningProcs = @(Get-Process -Name 'ukapps' -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -and [string]::Equals([System.IO.Path]::GetFullPath($_.Path), $expectedPath, [System.StringComparison]::OrdinalIgnoreCase)
    })

    if ($runningProcs.Count -gt 0) {
        $wasRunning = $true
        if (Test-Path $UkAppsExe) {
            & $UkAppsExe --quit
        }
        $runningProcs | Wait-Process -Timeout 3 -ErrorAction SilentlyContinue
    }

    & cmake --install $BuildDir --prefix $RepoRoot
    if ($LASTEXITCODE -ne 0) {
        throw "CMake install failed with exit code $LASTEXITCODE."
    }

    # Restart ukapps.exe in background mode if it was running prior to install.
    if ($wasRunning -and (Test-Path $UkAppsExe)) {
        Start-Process -FilePath $UkAppsExe -ArgumentList '--background'
    }
}

# Print paths of built and installed executables.
Write-Host "Built executables:"
Get-ChildItem -Path $BuildDir -Filter '*.exe' -File -ErrorAction SilentlyContinue | ForEach-Object {
    Write-Host "  $($_.FullName)"
}

if ($Install -and (Test-Path $BinDir)) {
    Write-Host "Installed executables:"
    Get-ChildItem -Path $BinDir -Filter '*.exe' -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object {
        Write-Host "  $($_.FullName)"
    }
}
