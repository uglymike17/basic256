#!/usr/bin/env bash
set -euo pipefail

APP_TARGET="basic256"
APP_BUNDLE="build/${APP_TARGET}.app"
ARTIFACT_NAME="${ARTIFACT_NAME:-basic256-MacOS.zip}"

# Architecture to build for. The matrix passes TARGET_ARCH (arm64 or x86_64);
# falling back to the runner's own architecture keeps the script usable by hand
# on either kind of Mac. Both values are valid CMAKE_OSX_ARCHITECTURES entries.
TARGET_ARCH="${TARGET_ARCH:-$(uname -m)}"

# Oldest macOS the app should run on. Without this, the minimum is inherited
# from whatever image the build happened on, so it creeps upwards silently
# every time GitHub advances its runner labels.
#
# 15.0 matches what the app actually needs. Qt's own libraries declare 14.0,
# but on Apple Silicon (Homebrew Qt) macdeployqt also copies in Homebrew
# dependencies built for the runner image -- libpcre2 and the virtual-keyboard
# plugin both require 15 -- and the bundle is only as portable as its least portable library. Declaring 14 here
# would give an app that launches on 14 and then dies when dyld reaches one of
# those, which is a worse failure than an honest "requires macOS 15".
#
# 15 is also the practical floor: GitHub's oldest Intel image is macos-15, so
# the Intel build cannot be produced against anything older. Lowering this means
# moving both builds to an older image AND checking what macdeployqt pulls in --
# see the bundled-library check at the end of package_macos.sh.
MACOS_DEPLOYMENT_TARGET="${MACOS_DEPLOYMENT_TARGET:-15.0}"

# Where Qt comes from. Apple Silicon uses Homebrew. Intel uses Qt's official
# prebuilt packages via aqtinstall, like the Linux and Windows builds: Homebrew
# no longer builds bottles for Intel macOS (Tier 3), so `brew install qt` there
# compiles all of Qt and its dependencies -- LLVM, z3, the WebEngine/Node.js
# stack -- from source and runs into the 6-hour job limit. Set QT_SOURCE=brew
# or QT_SOURCE=aqt to override the per-architecture default.
# 6.12.1, not the 6.11.1 the Linux/Windows builds use: official 6.11.1 on
# Intel crashes in its Cocoa plugin the first time a cursor is set
# (setOverrideCursor -> QImage::toCGImage -> CGColorSpaceGetType, bad
# access), which MainWindow::loadFile does on every start. 6.12.1 is also
# what Apple Silicon gets from Homebrew, so both Mac builds share one Qt.
QT_VERSION="${QT_VERSION:-6.12.1}"
if [ "${TARGET_ARCH}" = "x86_64" ]; then
    QT_SOURCE="${QT_SOURCE:-aqt}"
else
    QT_SOURCE="${QT_SOURCE:-brew}"
fi

if [ "${QT_SOURCE}" = "aqt" ]; then
    echo "==> Installing official Qt ${QT_VERSION} via aqtinstall..."
    # A venv of its own: the image's python3 may be "externally managed"
    # (PEP 668) and refuse a plain pip install.
    QT_ROOT="${RUNNER_TEMP:-${PWD}/.qt}/Qt"
    AQT_VENV="${RUNNER_TEMP:-${PWD}/.qt}/aqt-venv"
    python3 -m venv "${AQT_VENV}"
    "${AQT_VENV}/bin/python" -m pip install --quiet aqtinstall
    # Official macOS Qt is universal (arm64 + x86_64), installed as "macos".
    "${AQT_VENV}/bin/aqt" install-qt mac desktop "${QT_VERSION}" clang_64 \
        -m qtmultimedia qtserialport qtspeech -O "${QT_ROOT}"
    # Discover the installed subdir rather than assuming its name (aqt has
    # renamed it before: clang_64 -> macos).
    QT_PREFIX="$(find "${QT_ROOT}/${QT_VERSION}" -mindepth 1 -maxdepth 1 -type d | head -n1)"
    if [ ! -x "${QT_PREFIX}/bin/macdeployqt" ]; then
        echo "aqtinstall did not produce a usable Qt under ${QT_ROOT}/${QT_VERSION}" >&2
        find "${QT_ROOT}" -maxdepth 3 >&2 || true
        exit 1
    fi
else
    echo "==> Installing Qt6 via Homebrew..."
    brew install qt
    # Homebrew's prefix is architecture-dependent -- /opt/homebrew on Apple
    # Silicon, /usr/local on Intel -- so ask brew instead of hardcoding either.
    QT_PREFIX="$(brew --prefix qt)"
fi
echo "==> Qt prefix: ${QT_PREFIX}"

# Export into the current shell so the CMake call below finds Qt right now...
export PATH="${QT_PREFIX}/bin:$PATH"

# ...and into GITHUB_PATH so later workflow steps (macdeployqt in the packaging
# script) find it too. Guarded so a local run outside Actions still works.
if [ -n "${GITHUB_PATH:-}" ]; then
    echo "${QT_PREFIX}/bin" >> "$GITHUB_PATH"
fi

echo "==> Configuring CMake for macOS ${TARGET_ARCH} (min ${MACOS_DEPLOYMENT_TARGET})..."
cmake -B build -S . \
    -DCMAKE_PREFIX_PATH="${QT_PREFIX}" \
    -DCMAKE_OSX_ARCHITECTURES="${TARGET_ARCH}" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOS_DEPLOYMENT_TARGET}" \
    -DCMAKE_BUILD_TYPE=Release

echo "==> Building Project..."
cmake --build build --config Release

# Report what actually came out. Both of these have failed silently before: a
# wrong architecture only shows up as "app is damaged" on a user's machine, and
# a drifting minimum OS only shows up as "requires a newer version of macOS".
BIN="${APP_BUNDLE}/Contents/MacOS/${APP_TARGET}"
if [ -x "${BIN}" ]; then
    echo "==> Built binary architecture: $(lipo -archs "${BIN}")"

    APP_MIN="$(vtool -show-build "${BIN}" 2>/dev/null | awk '/minos/{print $2; exit}')"
    echo "==> Binary minimum macOS: ${APP_MIN:-unknown}"
fi

# NOTE: the bundled *libraries* are deliberately checked in package_macos.sh
# instead of here. macdeployqt has not run at this point, so the bundle holds
# only our own binary -- scanning for Qt libraries here finds nothing and
# reports a reassuring "unknown" rather than the truth.
