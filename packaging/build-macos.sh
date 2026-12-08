#!/usr/bin/env bash
# 在 macOS 上构建 Codex Proxy Switcher
# 前置：Xcode Command Line Tools + Qt 6.5+（brew install qt 或官方安装器）
# 用法：./packaging/build-macos.sh [/path/to/Qt/6.8.1/macos]

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

QT_DIR="${1:-}"

ARGS=(-S . -B build -DCMAKE_BUILD_TYPE=Release)
if [[ -n "$QT_DIR" ]]; then
  ARGS+=(-DCMAKE_PREFIX_PATH="$QT_DIR")
fi

echo "==> 配置"
cmake "${ARGS[@]}"

echo "==> 编译"
cmake --build build --config Release --parallel

APP="build/CodexProxySwitcher.app"
echo "==> 收集 Qt 依赖"
if [[ -n "$QT_DIR" ]]; then
  "$QT_DIR/bin/macdeployqt" "$APP" -always-overwrite
else
  macdeployqt "$APP" -always-overwrite
fi

rm -rf dist
mkdir -p dist
cp -R "$APP" dist/

echo "==> 打包 zip"
ditto -c -k --sequesterRsrc --keepParent "dist/CodexProxySwitcher.app" "CodexProxySwitcher-macos.zip"

echo ""
echo "完成：dist/CodexProxySwitcher.app  以及 CodexProxySwitcher-macos.zip"
echo "首次运行如被 Gatekeeper 拦截：xattr -dr com.apple.quarantine dist/CodexProxySwitcher.app"