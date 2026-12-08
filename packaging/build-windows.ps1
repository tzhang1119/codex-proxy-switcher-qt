# 在 Windows 上构建并打包 Codex Proxy Switcher
#
# 前置条件：
#   1. Visual Studio 2022（含“使用 C++ 的桌面开发”）
#   2. Qt 6.5+ msvc2022_64 套件，例如 C:\Qt\6.8.1\msvc2022_64
#   3. CMake 3.19+ 在 PATH 中（或已安装到 VS 自带目录）
#
# 用法：
#   .\packaging\build-windows.ps1 -QtDir C:\Qt\6.8.1\msvc2022_64

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$QtDir,
    [string]$BuildDir = "build",
    [string]$DistDir  = "dist",
    [ValidateSet("Release", "Debug")][string]$Config = "Release",
    [string]$Generator = "Visual Studio 17 2022",
    [string]$Arch = "x64"
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if (-not (Test-Path (Join-Path $QtDir "bin\windeployqt.exe"))) {
    throw "未在 $QtDir\bin 下找到 windeployqt.exe，请确认 -QtDir 指向 Qt 的编译器套件目录（如 C:\Qt\6.8.1\msvc2022_64）"
}

Write-Host "==> 配置 CMake" -ForegroundColor Cyan
cmake -S . -B $BuildDir -G $Generator -A $Arch `
    -DCMAKE_PREFIX_PATH="$QtDir" `
    -DCMAKE_BUILD_TYPE=$Config
if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }

Write-Host "==> 编译" -ForegroundColor Cyan
cmake --build $BuildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw "编译失败" }

Write-Host "==> 收集产物到 $DistDir" -ForegroundColor Cyan
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

$exe = Join-Path $BuildDir "$Config\CodexProxySwitcher.exe"
if (-not (Test-Path $exe)) { throw "未找到可执行文件：$exe" }
Copy-Item $exe $DistDir -Force

Write-Host "==> windeployqt 收集 Qt 依赖与 VC 运行时" -ForegroundColor Cyan
& (Join-Path $QtDir "bin\windeployqt.exe") `
    --release `
    --compiler-runtime `
    --no-translations `
    --no-system-d3d-compiler `
    --no-opengl-sw `
    (Join-Path $DistDir "CodexProxySwitcher.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt 失败" }

$zip = Join-Path $root "CodexProxySwitcher-win-x64-$Config.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $DistDir "*") -DestinationPath $zip

Write-Host ""
Write-Host "完成：" -ForegroundColor Green
Write-Host "  目录 : $DistDir"
Write-Host "  压缩包: $zip"