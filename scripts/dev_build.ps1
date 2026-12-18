# Human-facing build helper (NOT for AI automated GUI testing).
# Builds into build/ by default. AI agents must use scripts/run_tests_isolated.ps1 instead.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\dev_build.ps1
#   ... -Config Release -Target GEEditor -Run
param(
    [string]$Config = 'Release',
    [string]$Target = 'GEEditor',
    [string]$BuildDir = 'build',
    [switch]$Run
)

$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) 'common.ps1')

$repoRoot = Get-GeRepoRoot
$tc = Initialize-GeToolchain -RepoRoot $repoRoot
if (-not $tc.CmakeExe) {
    Write-Host 'ERROR: cmake not found. Install CMake or unpack portable toolchain into .toolchain/.'
    exit 127
}

$buildPath = Join-Path $repoRoot $BuildDir
$cache = Join-Path $buildPath 'CMakeCache.txt'
if (-not (Test-Path $cache)) {
    $argsList = @('-B', $buildPath, '-S', $repoRoot, '-DCMAKE_BUILD_TYPE=' + $Config)
    if ($tc.HasLocalCompiler) {
        $gcc = Join-Path $tc.MingwBin 'gcc.exe'
        $gxx = Join-Path $tc.MingwBin 'g++.exe'
        $ninja = $tc.NinjaExe
        if (-not (Test-Path $ninja)) { $ninja = $tc.NinjaOnPath }
        if ($ninja) {
            $argsList += @('-G', 'Ninja', '-DCMAKE_MAKE_PROGRAM=' + $ninja,
                           '-DCMAKE_C_COMPILER=' + $gcc, '-DCMAKE_CXX_COMPILER=' + $gxx)
        }
    }
    if ($env:GE_DEPS_MIRROR) { $argsList += @('-DGE_DEPS_MIRROR=' + $env:GE_DEPS_MIRROR) }
    & $tc.CmakeExe @argsList
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

& $tc.CmakeExe --build $buildPath --config $Config --parallel 2 --target $Target
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Run) {
    $exe = Join-Path $buildPath ("bin\$Target.exe")
    Write-Host "Launching $exe (manual GUI run)"
    & $exe
}
