# Shared helpers for GEngine PowerShell scripts.
# All PATH modifications are PROCESS-LOCAL ONLY (never system/user PATH).

function Get-GeRepoRoot {
    return (Split-Path -Parent $PSScriptRoot)
}

function Initialize-GeToolchain {
    param([string]$RepoRoot)

    $toolRoot = Join-Path $RepoRoot '.toolchain'
    $added = @()
    $hasLocalCompiler = $false

    # Portable CMake (PyPI cmake wheel layout: py\cmake\data\bin)
    $cmakeCandidates = @(
        (Join-Path $toolRoot 'cmake\bin\cmake.exe'),
        (Join-Path $toolRoot 'py\cmake\data\bin\cmake.exe')
    )
    foreach ($c in $cmakeCandidates) {
        if (Test-Path $c) {
            $dir = Split-Path -Parent $c
            if (($env:Path -split ';') -notcontains $dir) {
                $env:Path = "$dir;$env:Path"
                $added += $dir
            }
            break
        }
    }

    # Portable MinGW-w64
    $mingwBin = Join-Path $toolRoot 'mingw64\bin'
    if (Test-Path (Join-Path $mingwBin 'g++.exe')) {
        if (($env:Path -split ';') -notcontains $mingwBin) {
            $env:Path = "$mingwBin;$env:Path"
            $added += $mingwBin
        }
        $hasLocalCompiler = $true
    }

    # Portable Ninja (bundled inside mingw64\bin if unpacked there)
    $ninja = Join-Path $mingwBin 'ninja.exe'

    # Optional local env overrides (gitignored), e.g. GE_DEPS_MIRROR
    $envFile = Join-Path $toolRoot 'env.ps1'
    if (Test-Path $envFile) { . $envFile }

    return [pscustomobject]@{
        HasLocalCompiler = $hasLocalCompiler
        MingwBin         = $mingwBin
        NinjaExe         = $ninja
        CmakeExe         = (Get-Command cmake.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
        NinjaOnPath      = (Get-Command ninja.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
    }
}

function Start-GeHiddenProcess {
    param(
        [string]$FilePath,
        [string[]]$ArgumentList,
        [string]$WorkingDirectory,
        [string]$StdOutLog,
        [string]$StdErrLog,
        [switch]$IdlePriority
    )
    $params = @{
        FilePath               = $FilePath
        ArgumentList           = $ArgumentList
        WorkingDirectory       = $WorkingDirectory
        WindowStyle            = 'Hidden'
        PassThru               = $true
    }
    if ($StdOutLog) { $params.RedirectStandardOutput = $StdOutLog }
    if ($StdErrLog) { $params.RedirectStandardError = $StdErrLog }
    $proc = Start-Process @params
    # Touch Handle so ExitCode is populated later (PowerShell Start-Process quirk).
    try { $null = $proc.Handle } catch { }
    if ($IdlePriority) {
        try { $proc.PriorityClass = [System.Diagnostics.ProcessPriorityClass]::Idle } catch { }
    }
    return $proc
}
