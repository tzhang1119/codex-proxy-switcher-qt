# 用 Qt 官方的 MinGW 套件 + Ninja 构建 Windows 版，并部署成可直接分发的目录。
# 不需要 Visual Studio，适合只装了 Qt 在线安装器（MinGW 套件）的机器。
#
# 用法示例：
#   .\packaging\build-windows-mingw.ps1 -QtKit C:\dev_tools\qt\6.11.3\mingw_64 -Zip
#
param(
    [Parameter(Mandatory = $true)]
    [string]$QtKit,                      # 例如 C:\Qt\6.8.1\mingw_64

    [string]$QtTools = '',               # 例如 C:\Qt\Tools，默认从 $QtKit 往上两级找
    [string]$BuildDir = 'build-mingw',
    [string]$DistDir  = 'dist',
    [string]$Config   = 'Release',
    [switch]$Zip
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if (-not (Test-Path $QtKit)) { throw "找不到 Qt 套件目录：$QtKit" }
if ([string]::IsNullOrWhiteSpace($QtTools)) {
    $QtTools = Join-Path (Split-Path -Parent (Split-Path -Parent $QtKit)) 'Tools'
}
if (-not (Test-Path $QtTools)) { throw "找不到 Qt Tools 目录：$QtTools（可用 -QtTools 指定）" }

$ninja   = Join-Path $QtTools 'Ninja\ninja.exe'
$cmake   = Join-Path $QtTools 'CMake_64\bin\cmake.exe'
$mingwBin = Get-ChildItem (Join-Path $QtTools 'mingw*') -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { Join-Path $_.FullName 'bin' } |
            Where-Object { Test-Path (Join-Path $_ 'g++.exe') } |
            Select-Object -First 1

if (-not (Test-Path $cmake))    { throw "找不到 cmake：$cmake" }
if (-not (Test-Path $ninja))    { throw "找不到 ninja：$ninja（Qt 安装器里勾选 Ninja）" }
if (-not $mingwBin)             { throw "在 $QtTools 下找不到带 g++.exe 的 mingw* 目录" }

$env:PATH = "$(Split-Path $cmake);$(Split-Path $ninja);$mingwBin;$QtKit\bin;$env:PATH"

Write-Host "Qt 套件 : $QtKit"
Write-Host "MinGW   : $mingwBin"
Write-Host "CMake   : $cmake"

$gxx = Join-Path $mingwBin 'g++.exe'
$gxxFwd = $gxx -replace '\\', '/'
# 注意：-D 参数一定要整体加引号，否则某些 PowerShell 版本会把 $Config 当字面量传进去
& $cmake -S . -B $BuildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config" "-DCMAKE_PREFIX_PATH=$QtKit" "-DCMAKE_CXX_COMPILER=$gxxFwd"
if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }

& $cmake --build $BuildDir
if ($LASTEXITCODE -ne 0) { throw "编译失败" }

$exe = Join-Path $BuildDir 'CodexProxySwitcher.exe'
if (-not (Test-Path $exe)) { throw "没有找到产物：$exe" }

New-Item -ItemType Directory -Force -Path $DistDir | Out-Null
Copy-Item $exe (Join-Path $DistDir 'CodexProxySwitcher.exe') -Force

$windeployqt = Join-Path $QtKit 'bin\windeployqt.exe'
& $windeployqt --release --compiler-runtime --no-translations `
    --no-system-d3d-compiler --no-opengl-sw (Join-Path $DistDir 'CodexProxySwitcher.exe')
if ($LASTEXITCODE -ne 0) { throw "windeployqt 失败" }

$sizeMb = [math]::Round(((Get-ChildItem $DistDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB), 1)
Write-Host "部署完成：$DistDir（$sizeMb MB）"

if ($Zip) {
    $zipName = Join-Path $root 'CodexProxySwitcher-win-x64-mingw.zip'
    if (Test-Path $zipName) { Remove-Item $zipName -Force }
    Compress-Archive -Path (Join-Path $DistDir '*') -DestinationPath $zipName
    Write-Host "已打包：$zipName"
}