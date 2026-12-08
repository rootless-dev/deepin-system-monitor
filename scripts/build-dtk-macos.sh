#!/usr/bin/env bash
# Builds the vendored DTK (3rdparty/dtk) for macOS and installs it into .deps/dtk.
#
# Homebrew prerequisites: qt cmake ninja pkgconf spdlog uchardet icu4c dbus
#
# Usage: scripts/build-dtk-macos.sh [Release|Debug]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_TYPE="${1:-Release}"
PREFIX="$ROOT/.deps/dtk"
BREW="$(brew --prefix)"
ICU="$(brew --prefix icu4c 2>/dev/null || true)"

COMMON_ARGS=(
  -G Ninja
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
  -DCMAKE_INSTALL_PREFIX="$PREFIX"
  -DCMAKE_PREFIX_PATH="$PREFIX;$BREW;$ICU"
  -DDTK5=OFF
  -DBUILD_EXAMPLES=OFF
  -DBUILD_TESTING=OFF
  -DBUILD_DOCS=OFF
  -DQT_NO_PRIVATE_MODULE_WARNING=ON
)

# dtkgui: no X11, no Wayland/Treeland, QtSvg instead of librsvg, no libqtxdg.
GUI_ARGS=(
  -DDTK_DISABLE_XCB=ON
  -DDTK_DISABLE_TREELAND=ON
  -DDTK_DISABLE_LIBRSVG=ON
  -DDTK_DISABLE_LIBXDG=ON
  -DDTK_DISABLE_EX_IMAGE_FORMAT=ON
)

build() {
  local name="$1"; shift
  echo "==> $name"
  cmake -S "$ROOT/3rdparty/dtk/$name" -B "$ROOT/build/dtk/$name" "${COMMON_ARGS[@]}" "$@"
  cmake --build "$ROOT/build/dtk/$name"
  cmake --install "$ROOT/build/dtk/$name"
}

# Order matters: each library finds the previous ones in $PREFIX.
build dtkcommon
build dtklog
build dtkcore
build dtkgui "${GUI_ARGS[@]}"
build dtkwidget -DBUILD_PLUGINS=OFF

echo "DTK installed into $PREFIX"
