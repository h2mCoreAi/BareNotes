param(
  [ValidateSet('Debug', 'Release')]
  [string]$Config = 'Release'
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$preset = if ($Config -eq 'Debug') { 'windows-clang-debug' } else { 'windows-clang-release' }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
  throw 'Visual Studio Build Tools were not found. Clang still needs the Windows SDK and MSVC libraries.'
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
  throw 'MSVC x64 tools were not found. Install Visual Studio Build Tools with the C++ workload.'
}

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) {
  throw "vcvars64.bat was not found at $vcvars"
}

$clang = Get-Command clang-cl -ErrorAction SilentlyContinue
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
$ninja = Get-Command ninja -ErrorAction SilentlyContinue
if (-not $clang) { throw 'clang-cl was not found. Install LLVM/Clang and put it on PATH.' }
if (-not $cmake) { throw 'cmake was not found. Install Kitware CMake and put it on PATH.' }
if (-not $ninja) { throw 'ninja was not found. Install Ninja and put it on PATH.' }

$command = @"
call `"$vcvars`" >nul && cmake --preset $preset -S `"$root`" && cmake --build --preset $preset
"@

cmd /c $command
if ($LASTEXITCODE -ne 0) {
  exit $LASTEXITCODE
}

Write-Host "Built $root\build\$preset\bin\BareNotes.exe"
