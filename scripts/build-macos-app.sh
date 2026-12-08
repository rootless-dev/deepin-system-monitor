#!/usr/bin/env bash
# Builds Deepin System Monitor for macOS from source, on this machine, and
# packages it as "Deepin System Monitor.app".
#
# Steps:
#   1. checks for the Xcode command line tools and Homebrew, and installs the
#      missing Homebrew dependencies
#   2. builds the vendored DTK into .deps/dtk, only when it is missing or was
#      built against another Qt version (DTK uses Qt private headers)
#   3. builds the app into build/rel
#   4. packages build/package/Deepin System Monitor.app and a zip
#
# Usage: scripts/build-macos-app.sh [--install]
#   --install   also copies the app into /Applications
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$ROOT/build/rel"
OUT_DIR="$ROOT/build/package"
APP_NAME="Deepin System Monitor"
DTK_STAMP="$ROOT/.deps/dtk/.built-with"
BREW_DEPS=(qt cmake ninja pkgconf spdlog uchardet icu4c dbus)

install_app=false
for arg in "$@"; do
  case "$arg" in
    --install) install_app=true ;;
    -h|--help) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "error: unknown option $arg (see --help)" >&2; exit 1 ;;
  esac
done

step() { echo; echo "==> $*"; }

step "checking the system"
[[ "$(uname -s)" == Darwin ]] || { echo "error: this port only builds on macOS" >&2; exit 1; }
if [[ "$(uname -m)" != arm64 ]]; then
  echo "warning: only tested on Apple Silicon; building for $(uname -m) anyway" >&2
fi
xcode-select -p >/dev/null 2>&1 \
  || { echo "error: Xcode command line tools missing; run: xcode-select --install" >&2; exit 1; }
command -v brew >/dev/null 2>&1 \
  || { echo "error: Homebrew missing; see https://brew.sh" >&2; exit 1; }

step "Homebrew dependencies"
missing=()
for dep in "${BREW_DEPS[@]}"; do
  brew list --versions "$dep" >/dev/null 2>&1 || missing+=("$dep")
done
if ((${#missing[@]})); then
  echo "installing: ${missing[*]}"
  brew install "${missing[@]}"
else
  echo "all installed"
fi

step "DTK"
# DTK must be rebuilt whenever the libraries it was built against change
built_with="$(brew list --versions qt icu4c spdlog uchardet dbus)"
if [[ -f "$DTK_STAMP" && "$(cat "$DTK_STAMP")" == "$built_with" ]]; then
  echo "up to date in .deps/dtk"
else
  "$ROOT/scripts/build-dtk-macos.sh" Release
  printf '%s\n' "$built_with" > "$DTK_STAMP"
fi

step "app"
cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR"

step "app bundle"
"$ROOT/scripts/package-macos-app.sh" "$BUILD_DIR" "$OUT_DIR"

if $install_app; then
  step "installing into /Applications"
  rm -rf "/Applications/$APP_NAME.app"
  ditto "$OUT_DIR/$APP_NAME.app" "/Applications/$APP_NAME.app"
  echo "Installed: /Applications/$APP_NAME.app"
fi

echo
echo "Done: $OUT_DIR/$APP_NAME.app"
