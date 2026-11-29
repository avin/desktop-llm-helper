param(
    [string]$QtRoot = "C:\Qt"
)

# Prints NAME=path lines for the newest installed Qt (MinGW kit), Qt Installer Framework
# and MinGW toolchain under $QtRoot. Versions are compared numerically (6.10 > 6.8).
# Tools that are not found are simply not printed.

$ErrorActionPreference = "Stop"

function Get-NewestVersionDir {
    param(
        [string]$Parent,
        [string]$RequiredFile
    )

    if (-not (Test-Path -LiteralPath $Parent)) {
        return $null
    }
    Get-ChildItem -LiteralPath $Parent -Directory |
        Where-Object { $_.Name -match '^\d+(\.\d+)+$' -and (Test-Path -LiteralPath (Join-Path $_.FullName $RequiredFile)) } |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -First 1
}

$qt = Get-NewestVersionDir -Parent $QtRoot -RequiredFile "mingw_64\bin\windeployqt.exe"
if ($qt) {
    "QT_DIR=" + (Join-Path $qt.FullName "mingw_64")
}

$tools = Join-Path $QtRoot "Tools"

$ifw = Get-NewestVersionDir -Parent (Join-Path $tools "QtInstallerFramework") -RequiredFile "bin\binarycreator.exe"
if ($ifw) {
    "IFW_DIR=" + $ifw.FullName
}

# Toolchains are named like mingw1310_64; llvm-mingw* is not matched on purpose.
if (Test-Path -LiteralPath $tools) {
    $mingw = Get-ChildItem -LiteralPath $tools -Directory -Filter "mingw*_64" |
        Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "bin\g++.exe") } |
        Sort-Object { [int]($_.Name -replace '\D', '') } -Descending |
        Select-Object -First 1
    if ($mingw) {
        "MINGW_COMPILER_DIR=" + (Join-Path $mingw.FullName "bin")
    }
}
