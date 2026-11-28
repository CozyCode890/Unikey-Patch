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
$BuiltDll = Join-Path $BuildDir 'ukpatch.dll'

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

$Exe = Join-Path $RepoRoot 'UniKeyNT.exe'
$InstalledDll = Join-Path $RepoRoot 'ukpatch.dll'

if ($Install) {
    # Find running UniKeyNT.exe processes matching the repository root path.
    $wasRunning = $false
    $expectedPath = [System.IO.Path]::GetFullPath($Exe)
    $runningProcs = @(Get-Process -Name 'UniKeyNT' -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -and [string]::Equals([System.IO.Path]::GetFullPath($_.Path), $expectedPath, [System.StringComparison]::OrdinalIgnoreCase)
    })

    if ($runningProcs.Count -gt 0) {
        $wasRunning = $true

        # Load Win32 helper once to send WM_COMMAND Exit (1000) to "UniKey MainWnd".
        if (-not ('UniKeyWindowHelper' -as [type])) {
            Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class UniKeyWindowHelper {
    private const uint WM_COMMAND = 0x0111;
    private static readonly IntPtr ID_EXIT = new IntPtr(1000);

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr FindWindowEx(IntPtr hwndParent, IntPtr hwndChildAfter, string lpszClass, string lpszWindow);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);

    public static bool SendExit(int pid) {
        IntPtr hwnd = IntPtr.Zero;
        while ((hwnd = FindWindowEx(IntPtr.Zero, hwnd, "UniKey MainWnd", null)) != IntPtr.Zero) {
            uint windowPid = 0;
            GetWindowThreadProcessId(hwnd, out windowPid);
            if (windowPid == (uint)pid) {
                return PostMessage(hwnd, WM_COMMAND, ID_EXIT, IntPtr.Zero);
            }
        }
        return false;
    }
}
'@
        }

        foreach ($proc in $runningProcs) {
            [void][UniKeyWindowHelper]::SendExit($proc.Id)
        }

        $runningProcs | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
        $remaining = @(Get-Process -Name 'UniKeyNT' -ErrorAction SilentlyContinue | Where-Object {
            $_.Path -and [string]::Equals([System.IO.Path]::GetFullPath($_.Path), $expectedPath, [System.StringComparison]::OrdinalIgnoreCase)
        })
        if ($remaining.Count -gt 0) {
            throw 'UniKey did not exit; close it from the tray and re-run'
        }
    }

    # Deploy built DLL beside UniKeyNT.exe and ensure the loader import is patched.
    Copy-Item -Path $BuiltDll -Destination $InstalledDll -Force

    & python (Join-Path $RepoRoot 'patches\loader\add_import.py') $Exe
    if ($LASTEXITCODE -ne 0) {
        throw "add_import.py failed with exit code $LASTEXITCODE."
    }

    # Relaunch UniKeyNT.exe if it was running before install.
    if ($wasRunning) {
        Start-Process -FilePath $Exe -WorkingDirectory $RepoRoot
    }
}

# Print built DLL path and install verification hint.
Write-Host "Built DLL:"
Write-Host "  $BuiltDll"

if ($Install) {
    Write-Host "Installed DLL:"
    Write-Host "  $InstalledDll"
    Write-Host "Verify status with:"
    Write-Host "  & `"$Exe`" --status"
}
