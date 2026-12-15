<#
.SYNOPSIS
  Builds the EverCad Windows installer (dist\EverCad-<version>-setup.exe).

.DESCRIPTION
  1. Builds the Qt program (evercad.exe) and its part library in Release mode.
  2. Gathers into <build>\installer-stage everything the program needs to run on a PC without Qt or
     Visual Studio: evercad.exe, the Qt DLLs and plugins (windeployqt), the Visual C++ runtime DLLs,
     the part library and the license texts.
  3. Runs Inno Setup's compiler on installer\evercad.iss.

  Needs: a configured Qt build folder (see docs\WINDOWS.md), built with Visual Studio 2022 (or its Build Tools)
  or with MinGW (Qt's MinGW kit), and Inno Setup 6 (https://jrsoftware.org/isinfo.php).

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\make_installer.ps1
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\make_installer.ps1 -BuildDir build-qtwin -OutputDir dist
#>
param(
    [string]$BuildDir = "build-qtwin",   # a CMake build folder configured with Qt (EVERCAD_QT on)
    [string]$OutputDir = "dist",         # where the setup .exe goes
    [string]$Iscc = ""                   # path to ISCC.exe; found automatically when empty
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (-not [System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir = Join-Path $root $BuildDir }
if (-not [System.IO.Path]::IsPathRooted($OutputDir)) { $OutputDir = Join-Path $root $OutputDir }

function Fail([string]$msg) { Write-Host "error: $msg" -ForegroundColor Red; exit 1 }
function Step([string]$msg) { Write-Host "== $msg" -ForegroundColor Cyan }

# ---------------------------------------------------------------- version, Qt, tools
$version = (Select-String -Path (Join-Path $root "CMakeLists.txt") -Pattern 'project\(EverCad VERSION ([0-9.]+)').Matches[0].Groups[1].Value
if (-not $version) { Fail "no 'project(EverCad VERSION x.y)' line in CMakeLists.txt" }

$cache = Join-Path $BuildDir "CMakeCache.txt"
if (-not (Test-Path $cache)) { Fail "$BuildDir is not a configured CMake build folder (see docs\WINDOWS.md)" }
$qtLine = Select-String -Path $cache -Pattern '^Qt6_DIR:PATH=(.+)$'
if (-not $qtLine) { Fail "$BuildDir was not configured with Qt (no Qt6_DIR in CMakeCache.txt)" }
$qtPrefix = (Resolve-Path (Join-Path $qtLine.Matches[0].Groups[1].Value "..\..\..")).Path
$windeployqt = Join-Path $qtPrefix "bin\windeployqt.exe"
if (-not (Test-Path $windeployqt)) { Fail "windeployqt.exe not found in $qtPrefix\bin" }

if (-not $Iscc) {
    $candidates = @(
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe")
    $Iscc = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Iscc -or -not (Test-Path $Iscc)) { Fail "Inno Setup 6 (ISCC.exe) not found; install it or pass -Iscc" }

# MinGW or Visual Studio: a MinGW build brings its own runtime DLLs (windeployqt copies them from the compiler's
# folder); a Visual Studio build needs the Visual C++ runtime DLLs.
$cxx = (Select-String -Path $cache -Pattern '^CMAKE_CXX_COMPILER:\w+=(.+)$').Matches[0].Groups[1].Value
$mingw = $cxx -match '(g\+\+|c\+\+|gcc|clang\+\+)(\.exe)?$' -and $cxx -notmatch 'cl\.exe$'
if ($mingw) {
    $env:PATH = (Split-Path -Parent $cxx) + ";" + $env:PATH  # windeployqt finds the MinGW runtime through PATH
    $crt = $null
    Write-Host "EverCad $version, Qt $qtPrefix, MinGW $(Split-Path -Parent $cxx)"
} else {
# The Visual C++ runtime DLLs, copied next to the program (Microsoft allows this "app-local" deployment).
$crt = Get-ChildItem "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\*\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT",
                     "$env:ProgramFiles\Microsoft Visual Studio\2022\*\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT" -Directory -ErrorAction SilentlyContinue |
       Sort-Object FullName -Descending | Select-Object -First 1
if (-not $crt) { Fail "Visual C++ runtime folder (VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT) not found" }

Write-Host "EverCad $version, Qt $qtPrefix, runtime $($crt.FullName)"
}

# ---------------------------------------------------------------- build
Step "Building evercad (Release)"
if ($mingw) {
    & cmake --build $BuildDir --target evercad part_library
    $exe = Join-Path $BuildDir "evercad.exe"
} else {
    & cmake --build $BuildDir --config Release --target evercad part_library -- /m /v:minimal
    $exe = Join-Path $BuildDir "Release\evercad.exe"
}
if ($LASTEXITCODE -ne 0) { Fail "build failed" }
$library = Join-Path $BuildDir "library"
if (-not (Test-Path $exe)) { Fail "$exe was not built" }
if (-not (Test-Path $library)) { Fail "the part library ($library) was not built" }

# ---------------------------------------------------------------- stage
$stage = Join-Path $BuildDir "installer-stage"
Step "Gathering files in $stage"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exe $stage

$runtime = if ($mingw) { "--compiler-runtime" } else { "--no-compiler-runtime" }
& $windeployqt --release --no-translations $runtime --no-system-d3d-compiler --no-opengl-sw `
    --skip-plugin-types "generic,networkinformation,tls" (Join-Path $stage "evercad.exe") | Out-Null
if ($LASTEXITCODE -ne 0) { Fail "windeployqt failed" }

if ($crt) { Get-ChildItem $crt.FullName -Filter *.dll | Copy-Item -Destination $stage }

Copy-Item $library (Join-Path $stage "library") -Recurse
Get-ChildItem (Join-Path $stage "library") -Recurse -Filter ".stamp" | Remove-Item -Force

$lic = Join-Path $stage "licenses"
New-Item -ItemType Directory -Force $lic | Out-Null
# A license file missing from the working folder (e.g. third_party not checked out) is taken from git's HEAD.
function Copy-License([string]$rel, [string]$dest) {
    $src = Join-Path $root $rel
    if (Test-Path $src) { Copy-Item $src $dest; return }
    $text = & git -C $root show ("HEAD:" + ($rel -replace '\\', '/'))
    if ($LASTEXITCODE -ne 0) { Fail "license file $rel not found" }
    $text | Set-Content -Encoding UTF8 $dest
}
Copy-License "LICENSE" (Join-Path $lic "EverCad-LICENSE.txt")
Copy-License "THIRD_PARTY.md" (Join-Path $lic "THIRD_PARTY.md")
Copy-License "third_party\imgui\LICENSE.txt" (Join-Path $lic "DearImGui-LICENSE.txt")
Copy-License "third_party\licenses\OpenSKP-LICENSE.txt" (Join-Path $lic "OpenSKP-LICENSE.txt")
Copy-Item (Join-Path $root "installer\licenses\LGPL-3.0.txt") (Join-Path $lic "Qt-LGPL-3.0.txt")
Copy-Item (Join-Path $root "installer\licenses\GPL-3.0.txt") (Join-Path $lic "Qt-GPL-3.0.txt")
@"
EverCad uses the Qt 6 libraries (Qt Core, Gui, Widgets, OpenGL, OpenGLWidgets, PrintSupport), version
$(Split-Path -Leaf (Split-Path -Parent $qtPrefix)), under the GNU Lesser General Public License v3 (Qt-LGPL-3.0.txt,
which builds on Qt-GPL-3.0.txt). The Qt DLLs in this folder are unmodified and loaded at run time, so you may
replace them with other builds of the same Qt version. Qt's source code: https://download.qt.io/
Qt is a trademark of The Qt Company Ltd.
"@ | Set-Content -Encoding UTF8 (Join-Path $lic "Qt-NOTICE.txt")

$size = (Get-ChildItem $stage -Recurse -File | Measure-Object Length -Sum).Sum / 1MB
Write-Host ("{0} files, {1:N1} MB" -f (Get-ChildItem $stage -Recurse -File).Count, $size)

# ---------------------------------------------------------------- installer
Step "Compiling the installer"
New-Item -ItemType Directory -Force $OutputDir | Out-Null
& $Iscc /Q "/DAppVersion=$version" "/DStageDir=$stage" "/DOutputDir=$OutputDir" (Join-Path $root "installer\evercad.iss")
if ($LASTEXITCODE -ne 0) { Fail "Inno Setup failed" }
$setup = Join-Path $OutputDir "EverCad-$version-setup.exe"
Write-Host ("Done: {0} ({1:N1} MB)" -f $setup, ((Get-Item $setup).Length / 1MB)) -ForegroundColor Green
