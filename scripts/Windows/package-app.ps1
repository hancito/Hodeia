# package-app.ps1
# Builds the Windows installer (build\dist\Hodeia-<version>-x64.exe) from the
# deployed Release build with Inno Setup (package\windows\hodeia.iss).
#
# Usage (from the repo root):
#   .\scripts\hodeia.ps1 package               # build Release, then this script
#   .\scripts\Windows\package-app.ps1         # package the existing build\Release
#
# Requires Inno Setup 6.5.2+ or 7:  winget install JRSoftware.InnoSetup

[CmdletBinding()]
param(
    [string]$BuildDir
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $BuildDir) { $BuildDir = Join-Path $repoRoot "build\Release" }

if (-not (Test-Path (Join-Path $BuildDir "Hodeia.exe"))) {
    throw "Hodeia.exe not found in $BuildDir. Build Release first (scripts\hodeia.ps1 build Release)."
}

# Only package a Release build: a Debug exe needs the debug CRT/Qt DLLs,
# which are not redistributable.
$cache = Join-Path $BuildDir "CMakeCache.txt"
if ((Test-Path $cache) -and -not (Select-String -Path $cache -Pattern '^CMAKE_BUILD_TYPE:STRING=Release$' -Quiet)) {
    throw "$BuildDir is not a Release build."
}

# --- Locate the Inno Setup compiler -------------------------------------------
$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    $candidates = foreach ($ver in "7", "6") {
        "${env:ProgramFiles(x86)}\Inno Setup $ver\ISCC.exe"
        "$env:ProgramFiles\Inno Setup $ver\ISCC.exe"
        "$env:LOCALAPPDATA\Programs\Inno Setup $ver\ISCC.exe"
    }
    $iscc = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $iscc) { throw "Inno Setup (ISCC.exe) not found. Install it: winget install JRSoftware.InnoSetup" }

# --- Version from CMakeLists.txt: project(... VERSION x.y ...) + suffix --------
$cmakeLists = Get-Content (Join-Path $repoRoot "CMakeLists.txt") -Raw
if ($cmakeLists -notmatch 'project\s*\(\s*Hodeia\s+VERSION\s+([0-9.]+)') {
    throw "Could not read the project version from CMakeLists.txt"
}
$numericVersion = $Matches[1]
$suffix = ""
if ($cmakeLists -match 'set\s*\(\s*HODEIA_VERSION_SUFFIX\s+"([^"]*)"') { $suffix = $Matches[1] }
$version = "$numericVersion$suffix"

# --- Build number of the bundled VC++ redistributable -------------------------
$redist = Join-Path $BuildDir "vc_redist.x64.exe"
if (-not (Test-Path $redist)) { throw "vc_redist.x64.exe not found in $BuildDir (windeployqt stages it)." }
$redistBuild = (Get-Item $redist).VersionInfo.FileBuildPart

# --- Every imported DLL is shipped or part of Windows ---------------------------
# A library of the build machine (OpenSSL...) must not become a dependency: the
# installed app would not start.
$dumpbin = (Get-Command dumpbin -ErrorAction SilentlyContinue).Source
if (-not $dumpbin) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $dumpbin = & $vswhere -latest -products * -find "VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe" |
            Select-Object -Last 1
    }
}
if (-not $dumpbin) { throw "dumpbin.exe not found (Visual Studio C++ tools)." }

# Same exclusions as hodeia.iss: these folders are not shipped.
$root = (Resolve-Path $BuildDir).Path.TrimEnd("\")
$binaries = Get-ChildItem $root -Recurse -File | Where-Object {
    $_.Extension -in ".dll", ".exe" -and $_.Name -ne "vc_redist.x64.exe" -and
    $_.FullName.Substring($root.Length) -notmatch '^\\(CMakeFiles|src|vcpkg_installed|\.qt|\.rcc)\\'
}
# Windows finds them next to Hodeia.exe, never in the plugin folders.
$shipped = @{}
$binaries | Where-Object { $_.DirectoryName -eq $root } | ForEach-Object { $shipped[$_.Name] = $true }
# Installed by the bundled vc_redist or by the GPU driver.
$provided = '^(msvcp140|vcruntime140|concrt140|vcomp140|vccorlib140)|^nvcuda\.dll$'
# Names only: the runner's System32 may hold more than Windows itself.
$foreign = '^(libssl|libcrypto|libcurl|zlib)'

$missing = foreach ($binary in $binaries) {
    $output = & $dumpbin /nologo /dependents $binary.FullName
    if ($LASTEXITCODE -ne 0) { throw "dumpbin failed on $($binary.FullName)" }
    foreach ($line in $output) {
        if ($line -notmatch '^\s{4}(\S+\.(dll|drv))\s*$') { continue }
        $name = $Matches[1]
        if ($shipped.ContainsKey($name) -or $name -match $provided -or
            $name -match '^(api|ext)-ms-' -or
            ($name -notmatch $foreign -and (Test-Path "$env:SystemRoot\System32\$name"))) { continue }
        "$($binary.FullName.Substring($root.Length + 1)) needs $name"
    }
}
if ($missing) { throw "DLLs missing from the package:`n  $($missing -join "`n  ")" }
Write-Host ">> DLL imports: $(@($binaries).Count) binaries checked"

# --- Compile -------------------------------------------------------------------
$iss = Join-Path $repoRoot "package\windows\hodeia.iss"
Write-Host ">> Inno Setup: Hodeia $version (VC++ runtime build $redistBuild)"
& $iscc "/DAppVersion=$version" "/DAppVersionNumeric=$numericVersion" "/DBuildDir=$((Resolve-Path $BuildDir).Path)" "/DVCRedistBuild=$redistBuild" $iss
if ($LASTEXITCODE -ne 0) { throw "ISCC failed" }

# --- GitHub release assets are capped at 2 GiB per file --------------------------
$installer = Join-Path $repoRoot "build\dist\Hodeia-$version-x64.exe"
$sizeBytes = (Get-Item $installer).Length
$sizeGiB = [math]::Round($sizeBytes / 1GB, 2)
if ($sizeBytes -ge 2GB) {
    throw "Installer is $sizeGiB GiB: GitHub release assets must be under 2 GiB. Ship a smaller bundled model."
}

Write-Host ""
Write-Host "Installer: $installer ($sizeGiB GiB)"
