#!/bin/bash
# 串口调试平台 Windows 构建脚本
# 用法: ./scripts/make.sh [all|test|clean|rebuild]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
BUILD_TYPE="${BUILD_TYPE:-Release}"

export PATH="/ucrt64/bin:$PATH"

configure_and_build() {
    cmake -S "$PROJECT_DIR" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DBUILD_TESTS=ON
    cmake --build "$BUILD_DIR" --parallel "${BUILD_JOBS:-8}"
}

cmd="${1:-all}"
case "$cmd" in
    all)
        configure_and_build
        echo "构建完成: $BUILD_DIR/bin/serial-monitor.exe"
        ;;
    test)
        configure_and_build
        ctest --test-dir "$BUILD_DIR" --output-on-failure
        ;;
    clean)
        rm -rf "$BUILD_DIR"
        echo "已清理: $BUILD_DIR"
        ;;
    rebuild)
        rm -rf "$BUILD_DIR"
        configure_and_build
        ctest --test-dir "$BUILD_DIR" --output-on-failure
        ;;
    *)
        echo "用法: $0 {all|test|clean|rebuild}"
        exit 1
        ;;
esac
