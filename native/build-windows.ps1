<#
.SYNOPSIS
    Builds and runs the native Windows (x86-64) game, horsemountain.exe: the C11 core in src/ with the Direct3D 11
    host in platform/windows/ (README.md, "Windows").

.DESCRIPTION
    Compiles with Zig's C compiler (zig cc, x86_64-windows-gnu: clang with the MinGW headers), as the macOS Makefile
    compiles with clang. MSVC's cl cannot build it: the shared procgen core (src/procgen/) uses GNU statement
    expressions, which clang and GCC accept and cl does not. The land, the rider's figure and the shaders are deflated by
    Node (tools/pack.mjs) and built into the program, so that horsemountain.exe is the whole game. The shaders are compiled
    by the program itself the first time it starts, and kept in %LOCALAPPDATA%\Grand Horse Mountain.

.EXAMPLE
    .\build-windows.ps1            # builds horsemountain.exe
.EXAMPLE
    .\build-windows.ps1 run        # builds, then opens the game on Grand Horse Mountain
.EXAMPLE
    .\build-windows.ps1 test       # builds, then runs the headless Direct3D self-test
.EXAMPLE
    .\build-windows.ps1 snap       # builds, then renders the parity snapshots into build\snap
#>
param(
    [ValidateSet('build', 'run', 'test', 'snap', 'clean')]
    [string]$Target = 'build'
)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$Exe = 'horsemountain.exe'
$Sources = @(
    'src/hm_files.c', 'src/hm_slice.c', 'src/hm_cdlod.c', 'src/hm_world.c', 'src/hm_anim.c', 'src/hm_spectacle.c', 'src/hm_models.c',
    'src/hm_ghost.c', 'src/hm_blaze.c', 'src/hm_give.c', 'src/hm_combat.c', 'src/hm_dungeon.c', 'src/hm_village.c', 'src/hm_peers.c', 'src/hm_game.c',
    'src/hm_audio.c', 'src/hm_scene.c',
    'src/procgen/hm_proc_mesh.c', 'src/procgen/hm_proc_trees.c', 'src/procgen/hm_proc_buildings.c',
    'src/procgen/hm_proc_dungeon.c', 'src/procgen/hm_proc_props.c', 'src/procgen/hm_proc_models.c', 'src/procgen/hm_proc_fine.c',
    'platform/windows/hm_windows.c', 'platform/windows/hm_win_render.c', 'platform/windows/hm_win_ui.c',
    'platform/windows/hm_win_baked.c'
)
$Libs = @('d3d11', 'dxgi', 'ole32', 'uuid', 'gdi32', 'user32', 'ws2_32')

function Invoke-Build {
    if (-not (Get-Command zig -ErrorAction SilentlyContinue)) {
        throw 'zig is not on the path: install it (winget install zig.zig), then open a new terminal.'
    }
    if (-not (Get-Command node -ErrorAction SilentlyContinue)) {
        throw 'node is not on the path: install it (winget install OpenJS.NodeJS.LTS), then open a new terminal.'
    }
    # What is built into the program: its land, its figure and its shaders, deflated.
    & node tools/pack.mjs
    if ($LASTEXITCODE -ne 0) { throw "packing failed ($LASTEXITCODE)" }
    $ccArgs = @('cc', '-target', 'x86_64-windows-gnu', '-std=c11', '-O2', '-Wall', '-Wextra',
                '-Isrc', '-Isrc/procgen', '-Iplatform/windows') + $Sources + @('-o', $Exe) + ($Libs | ForEach-Object { "-l$_" })
    & zig @ccArgs
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
    Write-Host "built $Exe"
}

switch ($Target) {
    'clean' {
        Remove-Item -Recurse -Force -ErrorAction SilentlyContinue build, $Exe, 'horsemountain.pdb'
    }
    'build' { Invoke-Build }
    'run' {
        Invoke-Build
        & ".\$Exe"
    }
    'test' {
        Invoke-Build
        & ".\$Exe" --self-test
        if ($LASTEXITCODE -ne 0) { throw "self-test failed ($LASTEXITCODE)" }
    }
    'snap' {
        Invoke-Build
        & ".\$Exe" --snap build\snap --snap-hud
        if ($LASTEXITCODE -ne 0) { throw "snapshots failed ($LASTEXITCODE)" }
    }
}
