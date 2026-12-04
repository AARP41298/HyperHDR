# Build HyperHDR for Windows (Release) and optionally run it.
#   .\build-windows.ps1            configure if needed, then build
#   .\build-windows.ps1 -Clean     wipe the CMake cache and reconfigure
#   .\build-windows.ps1 -Run       build, then start hyperhdr -d
param(
    [switch]$Clean,
    [switch]$Run,
    [string]$ToolkitDir = 'C:/forpath',                         # holds libjpeg-turbo64\
    [string]$QtCMakeDir = 'C:/Qt/6.12.1/msvc2022_64/lib/cmake',
    [string]$Generator  = 'Visual Studio 18 2026'
)

$ErrorActionPreference = 'Stop'
$repo  = $PSScriptRoot
$build = Join-Path $repo 'build'

$env:TOOLKIT_DIR       = $ToolkitDir
$env:CMAKE_PREFIX_PATH = $QtCMakeDir

if (-not (Test-Path (Join-Path $repo 'external/zstd/CMakeLists.txt'))) {
    git -C $repo submodule update --init --recursive
    if ($LASTEXITCODE) { throw 'git submodule update failed' }
}

New-Item -ItemType Directory -Force $build | Out-Null
if ($Clean) {
    Remove-Item -Recurse -Force (Join-Path $build 'CMakeCache.txt'), (Join-Path $build 'CMakeFiles') -ErrorAction SilentlyContinue
}

if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    cmake -S $repo -B $build -DPLATFORM=windows -G $Generator -A x64 -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE) { throw 'CMake configure failed' }
}

cmake --build $build --config Release -- '/m' '/verbosity:minimal'
if ($LASTEXITCODE) { throw 'Build failed' }

$exe = Join-Path $build 'bin/Release/hyperhdr.exe'
Write-Host "Built: $exe" -ForegroundColor Green

if ($Run) { & $exe -d }
