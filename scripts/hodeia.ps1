# Windows launcher of hodeia.cmake (MSVC environment, then CMake):
#   powershell -ExecutionPolicy Bypass -File scripts\hodeia.ps1 help
$ErrorActionPreference = "Stop"

# At a PowerShell prompt, cpu,vulkan arrives as an array.
$words = @($args | ForEach-Object { if ($_ -is [array]) { $_ -join "," } else { "$_" } })

# --- MSVC environment (unless run from a VS prompt) ----------------------------
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw "Visual Studio not found (vswhere.exe is missing)" }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "No Visual Studio with the C++ tools found" }
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvarsall.bat"
    Write-Host ">> MSVC environment: $vcvars"
    $bat = Join-Path ([System.IO.Path]::GetTempPath()) "hodeia-vsenv-$([guid]::NewGuid().ToString('N')).bat"
    Set-Content -Path $bat -Encoding Default -Value "@echo off", "call `"$vcvars`" x64 >nul", "set"
    try { $lines = & cmd.exe /c $bat } finally { Remove-Item $bat -ErrorAction SilentlyContinue }
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') { [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2]) }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw "cl.exe not found after vcvarsall.bat" }
}
foreach ($tool in "cmake", "ninja", "git") {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool not found on PATH" }
}

# Native commands: their stderr is not an error, the exit code is.
$ErrorActionPreference = "Continue"
& cmake -P (Join-Path $PSScriptRoot "hodeia.cmake") "--" $words
exit $LASTEXITCODE
