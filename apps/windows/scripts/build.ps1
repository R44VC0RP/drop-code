[CmdletBinding()]
param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$appRoot = Split-Path -Parent $PSScriptRoot
$preset = if ($Configuration -eq "Release") {
    "windows-release"
} else {
    "windows-debug"
}

foreach ($tool in @("cmake", "ninja", "zig", "git")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "DropCode build: '$tool' was not found on PATH."
    }
}

$zigVersion = (& zig version).Trim()
if ($zigVersion -ne "0.16.0") {
    throw "DropCode build: Zig 0.16.0 is required; found '$zigVersion'."
}

if (-not (Get-Command "cl.exe" -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} `
        "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "DropCode build: Visual Studio 2022 Build Tools were not found."
    }

    $visualStudioPath = & $vswhere `
        -latest `
        -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath
    if (-not $visualStudioPath) {
        throw "DropCode build: install the Desktop development with C++ workload."
    }

    $developerShellModule = Join-Path $visualStudioPath `
        "Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    Import-Module $developerShellModule
    Enter-VsDevShell `
        -VsInstallPath $visualStudioPath `
        -SkipAutomaticLocation `
        -DevCmdArguments "-arch=x64 -host_arch=x64"
}

Push-Location $appRoot
try {
    & cmake --preset $preset
    if ($LASTEXITCODE -ne 0) {
        throw "DropCode build: CMake configuration failed."
    }

    & cmake --build --preset $preset
    if ($LASTEXITCODE -ne 0) {
        throw "DropCode build: compilation failed."
    }
} finally {
    Pop-Location
}

$executable = Join-Path $appRoot "out\build\$preset\DropCode.exe"
Write-Output $executable
