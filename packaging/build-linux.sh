#!/usr/bin/env bash
# 在 Linux 上构建 Codex Proxy Switcher
# 前置：g++ / clang++、cmake 3.19+、Qt 6.5+ 开发包
#   Debian/Ubuntu: sudo apt install build-essential cmake qt6-base-dev libgl1-mesa-dev
#   Fedora:        sudo dnf install gcc-c++ cmake qt6-qtbase-devel
# 用法：./packaging/build-linux.sh

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "==> 配置"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

echo "==> 编译"
cmake --build build --parallel

rm -rf dist
mkdir -p dist
cp build/CodexProxySwitcher dist/

echo ""
echo "完成：dist/CodexProxySwitcher"

# 可选：用 linuxdeploy 打成 AppImage
#   wget https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
#   chmod +x linuxdeploy-x86_64.AppImage
#   ./linuxdeploy-x86_64.AppImage --appdir AppDir --executable dist/CodexProxySwitcher \
#       --desktop-file packaging/codex-proxy-switcher.desktop --icon-file icon.png --output appimage