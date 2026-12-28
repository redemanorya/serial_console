#!/bin/bash
# 串口调试平台 Windows 便携版打包脚本
# 前置条件: 在 MSYS2 UCRT64 中完成 Release 构建。
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
BIN_DIR="$BUILD_DIR/bin"
DIST_DIR="${DIST_DIR:-$PROJECT_DIR/dist}"
if [[ -z "${VERSION:-}" && -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    VERSION="$(sed -n 's/^SERIAL_APP_VERSION:STRING=//p' "$BUILD_DIR/CMakeCache.txt" | tr -d '\r')"
fi
if [[ -z "${VERSION:-}" ]]; then
    VERSION="$(tr -d '\r' < "$PROJECT_DIR/CMakeLists.txt" | sed -n 's/^set(serial_version_default "\([^"]*\)")$/\1/p')"
fi
PKG_NAME="SerialDebugPlatform-v${VERSION}-Windows-x64"
PORTABLE_DIR_NAME="${PORTABLE_DIR_NAME:-${PKG_NAME}-LogColor}"
if [[ ! "$PORTABLE_DIR_NAME" =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ||
      ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-rc[1-9][0-9]*)?$ ]]; then
    echo "Invalid package directory or version" >&2
    exit 1
fi
PACKAGE_TARGET="$DIST_DIR/$PORTABLE_DIR_NAME"
UCRT_BIN="/ucrt64/bin"

export PATH="$UCRT_BIN:/ucrt64/share/qt6/bin:$PATH"

for executable in serial-monitor.exe serial-monitor-cli.exe serial-update.exe; do
    if [ ! -f "$BIN_DIR/$executable" ]; then
        echo "错误: 未找到 $BIN_DIR/$executable，请先运行 ./scripts/make.sh rebuild"
        exit 1
    fi
done

mkdir -p -- "$DIST_DIR"
TEMP_DIR="$(mktemp -d "$DIST_DIR/.package.XXXXXXXX")"
trap 'case "$TEMP_DIR" in "$DIST_DIR"/.package.????????) rm -rf -- "$TEMP_DIR";; esac' EXIT
PKG_DIR="$TEMP_DIR/$PORTABLE_DIR_NAME"
mkdir -p "$PKG_DIR"
cp "$BIN_DIR/serial-monitor.exe" "$PKG_DIR/"
cp "$BIN_DIR/serial-monitor-cli.exe" "$PKG_DIR/"
cp "$BIN_DIR/serial-update.exe" "$PKG_DIR/"

windeployqt "$PKG_DIR/serial-monitor.exe" \
    --qmldir "$PROJECT_DIR/src/gui/qml" \
    --no-translations

cat > "$PKG_DIR/qt.conf" <<'EOF'
[Paths]
Prefix = .
Plugins = .
EOF

# windeployqt 不会收集所有 MSYS2 UCRT64 间接依赖，递归补齐可解析到的 DLL。
while true; do
    copied=0
    while IFS= read -r -d '' target; do
        while IFS= read -r dll_path; do
            [ -z "$dll_path" ] && continue
            dll="$(basename "$dll_path")"
            case "$dll" in Qt6*.dll) continue ;; esac
            if [ ! -f "$PKG_DIR/$dll" ]; then
                cp "$dll_path" "$PKG_DIR/"
                copied=$((copied + 1))
            fi
        done < <(ldd "$target" 2>/dev/null | grep -oE "${UCRT_BIN}/[^ ]+\.dll" || true)
    done < <(find "$PKG_DIR" -maxdepth 1 -type f \( -name '*.exe' -o -name '*.dll' \) -print0)
    [ "$copied" -eq 0 ] && break
done

cp "$PROJECT_DIR/LICENSE" "$PKG_DIR/"
cp "$PROJECT_DIR/README.md" "$PKG_DIR/"
if [ -f "$PROJECT_DIR/RELEASE_NOTES_v${VERSION}.md" ]; then
    cp "$PROJECT_DIR/RELEASE_NOTES_v${VERSION}.md" "$PKG_DIR/"
fi

if [[ "${UNSIGNED_TEST_BUILD:-0}" != 1 ]]; then
    powershell.exe -NoProfile -NonInteractive -File "$(cygpath -w "$PROJECT_DIR/deploy/write-integrity.ps1")" \
        -Version "$VERSION" -Directory "$(cygpath -w "$PKG_DIR")"
else
    echo "Unsigned test build: no integrity signature is available." >&2
fi

(
    cd "$TEMP_DIR"
    bsdtar -a -c -f "$PKG_NAME.zip" "$PORTABLE_DIR_NAME"
    sha256sum "$PKG_NAME.zip" > "$PKG_NAME.zip.sha256"
)

powershell.exe -NoProfile -NonInteractive -File "$(cygpath -w "$PROJECT_DIR/deploy/write-update-manifest.ps1")" \
    -Version "$VERSION" -Directory "$(cygpath -w "$TEMP_DIR")" -PortableOnly

if [ -e "$PACKAGE_TARGET" ]; then
    mv -T -- "$PACKAGE_TARGET" "$TEMP_DIR/previous"
fi
if ! mv -T -- "$PKG_DIR" "$PACKAGE_TARGET"; then
    if [ -e "$TEMP_DIR/previous" ] && ! mv -T -- "$TEMP_DIR/previous" "$PACKAGE_TARGET"; then
        trap - EXIT
        echo "Previous package is recoverable at $TEMP_DIR/previous" >&2
    fi
    exit 1
fi
mv -- "$TEMP_DIR/$PKG_NAME.zip" "$TEMP_DIR/$PKG_NAME.zip.sha256" "$TEMP_DIR/latest.json" "$DIST_DIR/"
echo "便携版目录: $PACKAGE_TARGET"
echo "发布压缩包: $DIST_DIR/$PKG_NAME.zip"
