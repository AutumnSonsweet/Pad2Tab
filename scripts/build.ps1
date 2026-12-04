# Release build + tests. Uses llvm-mingw from scoop when no compiler is on PATH.
param([string]$BuildDir = "build", [switch]$NoTests)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
  $llvm = Join-Path $env:USERPROFILE "scoop\apps\mingw-mstorsjo-llvm-ucrt\current\bin"
  if (Test-Path $llvm) { $env:PATH = "$llvm;$env:PATH" }
}
$shims = Join-Path $env:USERPROFILE "scoop\shims"
if (Test-Path $shims) { $env:PATH = "$shims;$env:PATH" }

$build = Join-Path $root $BuildDir
if (-not (Test-Path (Join-Path $build "build.ninja"))) {
  cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=windres
  if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
}
cmake --build $build
if ($LASTEXITCODE -ne 0) { throw "build failed" }
if (-not $NoTests) {
  & (Join-Path $build "pad2tab_tests.exe")
  if ($LASTEXITCODE -ne 0) { throw "tests failed" }
}
