param(
    [string]$VideoProbe=$env:PEN_VIDEO_PROBE,
    [string]$Python="",
    [switch]$Probe,
    [switch]$Test
)
$ErrorActionPreference='Stop'
if (!$VideoProbe) {
    $base=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    $source=Get-ChildItem -LiteralPath $base -Directory -Filter 'DeepSeek Harness*' | Select-Object -First 1
    if ($source) {
        $VideoProbe=Get-ChildItem -LiteralPath $source.FullName -Directory | ForEach-Object { Join-Path $_.FullName 'video_probe' } | Where-Object { Test-Path -LiteralPath "$_\miniapp-template\ui" } | Select-Object -First 1
    }
}
if (!$Python) { $Python=(Get-Command python.exe -ErrorAction Stop).Source }
$zig=Join-Path $VideoProbe 'tools\zig\ziglang\zig.exe'
$tpl=Join-Path $VideoProbe 'miniapp-template'
$stage=Join-Path $env:TEMP 'PenBenchBuild'
if (!(Test-Path -LiteralPath $zig)) { throw "Pass -VideoProbe <video_probe path>" }
$cc=Join-Path $stage 'zig.exe'
$env:ZIG_LIB_DIR=Join-Path (Split-Path $zig) 'lib'
$env:ZIG_GLOBAL_CACHE_DIR=Join-Path $stage 'cache'
$env:ZIG_LOCAL_CACHE_DIR=Join-Path $stage 'local'
$env:PYTHONUTF8='1'
$env:NODE_PATH=Join-Path $tpl 'node_modules\.pnpm\node_modules'
function Confirm-ProcessSuccess([string]$Step) {
    if ($LASTEXITCODE -ne 0) { throw "Failed: $Step ($LASTEXITCODE)" }
}
Push-Location -LiteralPath $PSScriptRoot
try {
    New-Item -ItemType Directory -Force -Path $stage,$env:ZIG_LOCAL_CACHE_DIR,$env:ZIG_GLOBAL_CACHE_DIR,'build','out','ui\libs','ui\assets','shots' | Out-Null
    if (!(Test-Path -LiteralPath $cc) -or (Get-Item $cc).LastWriteTime -ne (Get-Item $zig).LastWriteTime) {
        Copy-Item -LiteralPath $zig -Destination $cc -Force
    }
    $env:PEN_STAGE=$stage
    $flags=@('cc','-target','arm-linux-gnueabihf.2.23','-mcpu=cortex_a7','-std=gnu11','-O3','-Wall','-Wextra','-Ibuild','-Inative','-s')
    if ($Probe) {
        & $cc @flags test/rail_mock.c -o build/rail_mock
        Confirm-ProcessSuccess 'simulated regulator'
        & $cc @flags test/identity.c -o build/identity
        Confirm-ProcessSuccess 'read-only identity check'
        & $cc @flags test/probe.c test/state.c test/clock.c test/stress.c -ffunction-sections '-Wl,--gc-sections' -lm -o build/probe
        Confirm-ProcessSuccess 'probe'
        return
    }
    & $Python tools/glyphs.py
    Confirm-ProcessSuccess 'glyphs'
    & $cc @flags -fno-strict-aliasing -ffunction-sections '-Wl,--gc-sections' perflab/fbstream.c -ldl -lm -lpthread -o build/fbstream
    Confirm-ProcessSuccess 'video sink'
    & $Python tools/video_assets.py
    Confirm-ProcessSuccess 'temporary video overlay'
    & $cc @flags native/pbclock.c -o ui/assets/pbclock
    Confirm-ProcessSuccess 'clock helper'
    & $cc @flags -Wno-unused-function native/pbtext.c -ldl -o ui/assets/pbtext
    Confirm-ProcessSuccess 'offline helper'
    & $cc @flags -isystem "$tpl\jsapi\iot-miniapp-sdk\include" -shared -fPIC -fvisibility=hidden native/bench.c native/stress.c native/draw.c native/screen.c native/bridge.c native/boost.c native/textwork.c native/video.c -ldl -lm -o ui/libs/libjsapi_penbench.so
    Confirm-ProcessSuccess 'QuickJS module'
    & node.exe tools/package.cjs "$tpl\aiot-vue-cli"
    Confirm-ProcessSuccess 'package'
    if ($Test) {
        & $Python test/verify.py
        Confirm-ProcessSuccess 'verification'
    }
    Get-Item out/PenBench.amr | Format-Table Name,Length,LastWriteTime
} finally {
    Pop-Location
}

