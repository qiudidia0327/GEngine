# Fast isolated syntax check for a single (new) translation unit.
# Reuses the real compiler flags of an existing TU from build_agent\compile_commands.json so
# agents can iterate without touching the shared build or waiting for the build mutex.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_check_tu.ps1 -Template editor -File src\editor\anim_editor\AnimationEditor.cpp
#   ... -File a.cpp,b.cpp
# Templates: editor | scene | scripting | audio | ai | build | core | imgui | runtime
param(
    [Parameter(Mandatory = $true)][string[]]$File,
    [string]$Template = 'editor'
)
# PS 5.1 turns native stderr into terminating errors when EAP=Stop; rely on $LASTEXITCODE.
$ErrorActionPreference = 'Continue'
$repo = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($repo)) { $repo = 'D:\engine-poject' }
$map = @{
    editor    = 'src/editor/panels/SheetWorkspace.cpp'
    scene     = 'src/scene/SceneModule.cpp'
    scripting = 'src/scripting/LuaBindings.cpp'
    audio     = 'src/audio/AudioSystem.cpp'
    ai        = 'src/ai/AiRuntime.cpp'
    build     = 'src/build/AssetImport.cpp'
    core      = 'src/core/Application.cpp'
    imgui     = 'src/editor/shell/EditorShell.cpp'
    runtime   = 'src/runtime/main_runtime.cpp'
    test      = 'tests/unit/TestPhysics.cpp'
}
$tplRel = $map[$Template]
if (-not $tplRel) { Write-Output "Unknown template '$Template'"; exit 2 }
$db = Join-Path $repo 'build_agent\compile_commands.json'
if (-not (Test-Path $db)) { Write-Output 'NO_COMPILE_COMMANDS: run scripts\agent_build.ps1 -Reconfigure first'; exit 2 }
$raw = Get-Content -LiteralPath $db -Raw -Encoding UTF8
$entries = $raw | ConvertFrom-Json
$tpl = $entries | Where-Object { ($_.file -replace '\\', '/') -like "*$tplRel" } | Select-Object -First 1
if (-not $tpl) { Write-Output "Template TU not found in compile_commands: $tplRel"; exit 2 }
$cmd = $tpl.command
if (-not $cmd) { Write-Output 'compile_commands entry has no command field'; exit 2 }
# Tokenize respecting double quotes.
$tokens = [System.Collections.Generic.List[string]]::new()
$m = [regex]::Matches($cmd, '"((?:[^"\\]|\\.)*)"|(\S+)')
foreach ($x in $m) {
    if ($x.Groups[1].Success) { $tokens.Add($x.Groups[1].Value) } else { $tokens.Add($x.Groups[2].Value) }
}
$flags = [System.Collections.Generic.List[string]]::new()
for ($i = 1; $i -lt $tokens.Count; $i++) {
    $t = $tokens[$i]
    if ($t -eq '-o') { $i++; continue }
    if ($t -eq '-c') { continue }
    if ($t -eq '-MF' -or $t -eq '-MT' -or $t -eq '-MQ') { $i++; continue }
    if ($t -like '*.cpp' -or $t -like '*.c') { continue }
    if ($t -eq '-Wa,-mbig-obj') { continue }
    # Avoid reusing the template TU's object-level defines; keep everything else.
    $flags.Add($t)
}
$gxx = Join-Path $repo '.toolchain\mingw64\bin\g++.exe'
$env:Path = (Join-Path $repo '.toolchain\mingw64\bin') + ';' + $env:Path
$allOk = $true
foreach ($f in $File) {
    $full = $f
    if (-not [IO.Path]::IsPathRooted($full)) { $full = Join-Path $repo $f }
    if (-not (Test-Path -LiteralPath $full)) { Write-Output "MISSING: $full"; $allOk = $false; continue }
    Write-Output ("--- syntax check {0} (template {1})" -f $f, $Template)
    $argFile = Join-Path $env:TEMP ("ge_check_{0}.rsp" -f $PID)
    $lines = @()
    foreach ($fl in $flags) { $lines += $fl }
    $lines += '-fsyntax-only'
    $lines += ('"' + ($full -replace '\\', '/') + '"')
    Set-Content -LiteralPath $argFile -Value $lines -Encoding ASCII
    & $gxx ('@' + $argFile) 2>&1 | ForEach-Object { $_.ToString() } | Select-Object -First 60
    $code = $LASTEXITCODE
    Remove-Item -LiteralPath $argFile -Force -ErrorAction SilentlyContinue
    Write-Output ("EXIT={0}" -f $code)
    if ($code -ne 0) { $allOk = $false }
}
if ($allOk) { Write-Output 'SYNTAX_OK' } else { Write-Output 'SYNTAX_FAILED' }