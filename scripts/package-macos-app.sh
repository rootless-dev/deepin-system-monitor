#!/usr/bin/env bash
# Packages a built deepin-system-monitor into a self-contained macOS app bundle
# and zips it.
#
# Expects the app to be built already (scripts/build-dtk-macos.sh, then cmake).
# The bundle carries Qt, DTK and every other non-system library (macdeployqt),
# the DConfig defaults and the icon, and is signed ad hoc so it runs on Apple
# Silicon. It is not notarized: Gatekeeper asks for confirmation on first launch.
#
# Usage: scripts/package-macos-app.sh [build-dir] [output-dir]
#        defaults: build/rel  build/package
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$(cd "${1:-$ROOT/build/rel}" && pwd)"
OUT_DIR="${2:-$ROOT/build/package}"
APP_NAME="Deepin System Monitor"
EXE_NAME="deepin-system-monitor"
EXE="$BUILD_DIR/deepin-system-monitor-main/$EXE_NAME"
ICON_SVG="$ROOT/deepin-system-monitor-main/assets/icons/deepin/builtin/deepin-system-monitor.svg"
DSG_DIR="$BUILD_DIR/share/dsg"

VERSION="${VERSION:-$(sed -n 's/^ *set(VERSION \([0-9.]*\)).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)}"
# Homebrew's Qt and the libraries built here target the build machine's macOS
MIN_MACOS="$(sw_vers -productVersion | cut -d. -f1).0"
ARCH="$(uname -m)"

[[ -x "$EXE" ]] || { echo "error: $EXE not found; build the app first" >&2; exit 1; }
[[ -d "$DSG_DIR/configs" ]] || { echo "error: $DSG_DIR/configs not found; run cmake first" >&2; exit 1; }

APP="$OUT_DIR/$APP_NAME.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources/share"

echo "==> bundle layout"
cp "$EXE" "$APP/Contents/MacOS/$EXE_NAME"
sed -e "s/@VERSION@/$VERSION/g" -e "s/@MIN_MACOS@/$MIN_MACOS/g" \
    "$ROOT/assets/macos/Info.plist" > "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"
cp -R "$DSG_DIR" "$APP/Contents/Resources/share/"

echo "==> icon"
ICONSET="$(mktemp -d)/$EXE_NAME.iconset"
mkdir -p "$ICONSET"
# CoreSVG logs a harmless error per render for this SVG; the PNGs come out right
for size in 16 32 128 256 512; do
  sips -s format png -z "$size" "$size" "$ICON_SVG" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null 2>&1
  double=$((size * 2))
  sips -s format png -z "$double" "$double" "$ICON_SVG" --out "$ICONSET/icon_${size}x${size}@2x.png" >/dev/null 2>&1
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/$EXE_NAME.icns"
rm -rf "$(dirname "$ICONSET")"

echo "==> frameworks and plugins"
macdeployqt "$APP" -libpath="$ROOT/.deps/dtk/lib" -verbose=1

# macdeployqt copies every plugin of the deployed plugin types. The virtual
# keyboard and PDF plugins drag in Qt Quick/QML, which the app does not use and
# macdeployqt cannot fully resolve; drop them and what they pulled in.
rm -f "$APP/Contents/PlugIns/platforminputcontexts/libqtvirtualkeyboardplugin.dylib" \
      "$APP/Contents/PlugIns/imageformats/libqpdf.dylib"
rmdir "$APP/Contents/PlugIns/platforminputcontexts" 2>/dev/null || true
rm -rf "$APP"/Contents/Frameworks/QtQml*.framework \
       "$APP"/Contents/Frameworks/QtQuick*.framework \
       "$APP"/Contents/Frameworks/QtPdf*.framework \
       "$APP"/Contents/Frameworks/QtVirtualKeyboard*.framework

# The build tree's absolute rpaths are useless outside this machine
for rpath in $(otool -l "$APP/Contents/MacOS/$EXE_NAME" | awk '/LC_RPATH/ {getline; getline; print $2}'); do
  case "$rpath" in
    @*) ;;
    *) install_name_tool -delete_rpath "$rpath" "$APP/Contents/MacOS/$EXE_NAME" ;;
  esac
done

echo "==> check that every linked library is in the bundle or the system"
broken=0
while IFS= read -r -d '' file; do
  file -b "$file" | grep -q 'Mach-O' || continue
  # first line is the file itself; a dylib's next line is its own install name
  deps="$(otool -L "$file" | tail -n +2 | awk '{print $1}')"
  own="$(otool -D "$file" | tail -n +2)"
  while IFS= read -r dep; do
    [[ -z "$dep" || "$dep" == "$own" ]] && continue
    case "$dep" in
      /System/*|/usr/lib/*) continue ;;
      @executable_path/*) target="$APP/Contents/MacOS/${dep#@executable_path/}" ;;
      @loader_path/*) target="$(dirname "$file")/${dep#@loader_path/}" ;;
      @rpath/*) target="$APP/Contents/Frameworks/${dep#@rpath/}" ;;
      *) target="" ;;
    esac
    if [[ -z "$target" || ! -e "$target" ]]; then
      echo "  ${file#"$APP"/} -> $dep" >&2
      broken=1
    fi
  done <<< "$deps"
done < <(find "$APP/Contents" -type f -print0)
[[ $broken -eq 0 ]] || { echo "error: the bundle links libraries it does not carry" >&2; exit 1; }

echo "==> ad hoc signature"
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

echo "==> zip"
ZIP="$OUT_DIR/$EXE_NAME-$VERSION-macos-$ARCH.zip"
rm -f "$ZIP"
ditto -c -k --keepParent "$APP" "$ZIP"

echo "App: $APP"
echo "Zip: $ZIP"
