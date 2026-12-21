#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# package_Linux_x86_AppImage.sh
# Produces a self-contained BASIC256-Linux-x86_64.AppImage from the CMake
# build output.  Must be run from the repository root after build_Linux_x86.sh.
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail

# ── Configuration ─────────────────────────────────────────────────────────────
ARCH="x86_64"
QT_LIB="/usr/lib/x86_64-linux-gnu"
# Qt6 itself comes from aqtinstall (build_Linux_x86.sh exports QT_DIR via
# $GITHUB_ENV), not from a system apt package -- only non-Qt system libs
# (gstreamer, glib, etc.) still live under QT_LIB.
QT_PLUGIN_DIR="${QT_DIR:?QT_DIR not set - build_Linux_x86.sh must run first}/plugins"
GSTPLUG="${QT_LIB}/gstreamer-1.0"
APPDIR="$(pwd)/AppDir"
ARTIFACT_NAME="${ARTIFACT_NAME:-BASIC256-Linux-x86_64}"

# Qt's official builds bundle a sqldrivers plugin for every backend (Mimer,
# DB2, Firebird/ibase, MySQL, ODBC, PostgreSQL, SQLite) regardless of
# whether that backend's proprietary/optional client library is installed
# on this runner. BASIC256 only uses SQLite, and linuxdeploy's Qt plugin
# aborts on any bundled plugin with an unresolved dependency (this exact Qt
# tree already hit libqsqlmimer.so -> libmimerapi.so in
# package_Linux_x86.sh) -- so strip every driver but SQLite before
# deploying.
find "${QT_PLUGIN_DIR}/sqldrivers" -name '*.so' ! -name 'libqsqlite.so' -delete 2>/dev/null || true

# Avoid FUSE requirement on GitHub Actions runners; inherited by sub-processes
# (linuxdeploy-plugin-qt is also an AppImage and respects this flag)
export APPIMAGE_EXTRACT_AND_RUN=1

echo "==> Building AppDir at ${APPDIR}"

# ── AppDir skeleton ───────────────────────────────────────────────────────────
mkdir -p "${APPDIR}/usr/bin"
mkdir -p "${APPDIR}/usr/lib/gstreamer-1.0"
mkdir -p "${APPDIR}/usr/share/applications"
mkdir -p "${APPDIR}/usr/share/icons/hicolor/64x64/apps"
mkdir -p "${APPDIR}/usr/share/basic256"

# ── Binary & assets ───────────────────────────────────────────────────────────
cp build/basic256   "${APPDIR}/usr/bin/"
cp -r Examples      "${APPDIR}/usr/share/basic256/"
# Bundled module library, beside the binary so include "math.kbs" resolves
# (the interpreter searches <exe dir>/Modules, and the exe lives in usr/bin).
cp -r Modules       "${APPDIR}/usr/bin/"
cp README.md        "${APPDIR}/usr/share/basic256/" 2>/dev/null || true
cp Basic256-IDE.png Basic256-CLI.png Basic256-Web.png Basic256-Web_GraphicsOnly.png \
                    "${APPDIR}/usr/share/basic256/" 2>/dev/null || true
# Desktop/launcher icon: the real 64x64 BASIC256 app logo (same image the
# running app uses as its window icon), not a screenshot.
cp resources/icons/basic256.png "${APPDIR}/usr/share/icons/hicolor/64x64/apps/basic256.png"

# Root-level symlinks required by the AppImage specification
ln -sf "usr/share/icons/hicolor/64x64/apps/basic256.png" "${APPDIR}/basic256.png"

# ── Desktop file (AppImage spec: must exist, drives Name / Icon / Exec) ───────
cat > "${APPDIR}/usr/share/applications/basic256.desktop" << 'DESKTOP'
[Desktop Entry]
Version=1.0
Type=Application
Name=BASIC-256
Exec=basic256
Icon=basic256
Categories=Education;Science;ComputerScience;
Comment=Easy BASIC programming environment for children
Terminal=false
StartupWMClass=basic256
DESKTOP
ln -sf "usr/share/applications/basic256.desktop" "${APPDIR}/basic256.desktop"

# ── Custom AppRun ─────────────────────────────────────────────────────────────
# Written BEFORE linuxdeploy runs.  linuxdeploy preserves an existing AppRun,
# so this script is used as-is inside the final AppImage.
# It sets every env var that the generic linuxdeploy AppRun would miss:
# GStreamer plugin path, speech-dispatcher socket dir, and the XCB platform.
cat > "${APPDIR}/AppRun" << 'APPRUN'
#!/bin/sh
HERE="$(dirname "$(readlink -f "${0}")")"

export LD_LIBRARY_PATH="${HERE}/usr/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export QT_PLUGIN_PATH="${HERE}/usr/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="${HERE}/usr/plugins/platforms"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"

# GStreamer: point to the bundled plugin set; disable system scanner
export GST_PLUGIN_PATH="${HERE}/usr/lib/gstreamer-1.0"
export GST_PLUGIN_SYSTEM_PATH_1_0=""
export GST_REGISTRY_REUSE_PLUGIN_SCANNER="no"
# Write the plugin registry cache to user's cache dir, not the read-only AppImage
export GST_REGISTRY="${XDG_CACHE_HOME:-${HOME}/.cache}/basic256/gst-registry.bin"

# Qt reads the desktop's colours, light or dark, through a platform theme
# plugin. It picks the bundled GTK one by itself on GNOME-like desktops but
# not on others, such as labwc on the Raspberry Pi, so ask for it. A theme
# already set is kept only if this package carries its plugin: anything else
# cannot load here, and Raspberry Pi OS sets qt5ct, a Qt 5 plugin, for every
# session. Qt-based desktops (KDE, LXQt) are left to Qt's own choice.
case "${XDG_CURRENT_DESKTOP:-}" in
    *KDE*|*LXQt*|*LXQT*) ;;
    *) case "${QT_QPA_PLATFORMTHEME:-}" in
           gtk3|xdgdesktopportal) ;;
           *) export QT_QPA_PLATFORMTHEME=gtk3 ;;
       esac ;;
esac

exec "${HERE}/usr/bin/basic256" "$@"
APPRUN
chmod +x "${APPDIR}/AppRun"

# ── Qt plugins (pre-copy before linuxdeploy so TTS + media are guaranteed) ───
# linuxdeploy-plugin-qt can miss TTS/multimedia unless they are already
# present and listed in EXTRA_QT_PLUGINS.
# NOTE: Qt6 Multimedia plugins live under a "multimedia" plugin dir (e.g.
# libffmpegmediaplugin.so) -- Qt5's "mediaservice"/"audio" categories no
# longer exist (confirmed via linuxdeployqt's "plugin could not be found"
# warnings against this same aqt-installed Qt6 tree in package_Linux_x86.sh).
for subdir in texttospeech multimedia imageformats; do
    mkdir -p "${APPDIR}/usr/plugins/${subdir}"
    cp "${QT_PLUGIN_DIR}/${subdir}/"*.so \
       "${APPDIR}/usr/plugins/${subdir}/" 2>/dev/null || true
done

# ── Extra runtime libs not auto-detected by linuxdeploy ──────────────────────
cplib() { cp "${QT_LIB}/${1}" "${APPDIR}/usr/lib/" 2>/dev/null || true; }

# Speech / audio
cplib "libespeak-ng.so.*"
cplib "libspeechd.so.*"
cplib "libasound.so.*"
cplib "libpulse.so.*"
cplib "libpulse-simple.so.*"
cplib "libpulse-mainloop-glib.so.*"
cplib "libpipewire-0.3.so.*"

# GStreamer core (linuxdeploy only traces direct ELF deps; these are dlopen'd)
cplib "libgstreamer-1.0.so.*"
cplib "libgstbase-1.0.so.*"
cplib "libgstaudio-1.0.so.*"
cplib "libgstpbutils-1.0.so.*"

# ── GStreamer plugins → usr/lib/gstreamer-1.0 ─────────────────────────────────
echo "==> Copying GStreamer plugins"
# Not libgstlibav: it links the system's FFmpeg 4.4 (libavcodec.so.58), and
# linuxdeploy then bundles that FFmpeg with every codec, filter and ICU 70
# library it depends on -- about 150 MB, doubling the AppImage. Qt Multimedia
# already plays through its own FFmpeg (libffmpegmediaplugin.so), and the
# Raspberry Pi AppImage has never carried libgstlibav.
for p in libgstautodetect  libgstaudioconvert  libgstaudioresample \
          libgstplayback   libgstalsa          libgstpulseaudio    \
          libgstpipewire   libgstvolume        libgstcoreelements  \
          libgstwavparse   libgstaudioparsers  libgstmpegaudioparse \
          libgstmpg123     libgstogg           libgstvorbis        \
          libgstisomp4; do
    cp "${GSTPLUG}/${p}.so" "${APPDIR}/usr/lib/gstreamer-1.0/" 2>/dev/null || true
done

# ── Translations ──────────────────────────────────────────────────────────────
mkdir -p "${APPDIR}/usr/share/basic256/Translations"
cp build/*.qm "${APPDIR}/usr/share/basic256/Translations/" 2>/dev/null || true

# ── Download linuxdeploy tools into /tmp ─────────────────────────────────────
# Downloading to /tmp (not the workspace root) keeps the workspace clean so
# the CI upload glob "*.AppImage" only picks up the final BASIC256 AppImage.
# linuxdeploy searches for the plugin in the same directory as itself, so
# both files must share the same directory.
TOOLS_DIR="/tmp/linuxdeploy_tools"
mkdir -p "${TOOLS_DIR}"
echo "==> Downloading linuxdeploy tools to ${TOOLS_DIR}"
wget -q -P "${TOOLS_DIR}" "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-${ARCH}.AppImage"
wget -q -P "${TOOLS_DIR}" "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-${ARCH}.AppImage"
chmod +x "${TOOLS_DIR}/linuxdeploy-${ARCH}.AppImage" \
         "${TOOLS_DIR}/linuxdeploy-plugin-qt-${ARCH}.AppImage"

# ── Deploy Qt dependencies and produce .AppImage ──────────────────────────────
# QMAKE: tells the Qt plugin where to find Qt's own tools and plugin dirs.
# EXTRA_QT_PLUGINS: forces the Qt plugin to deploy TTS / media / audio even
#   when they are not directly linked (they are dlopen'd at runtime).
# --output appimage always writes to the current working directory (workspace
#   root), regardless of where the tool binary lives.
export QMAKE="${QT_DIR}/bin/qmake"
export QML_SOURCES_PATHS="."
export EXTRA_QT_PLUGINS="texttospeech;multimedia;imageformats"
export VERSION
VERSION="$(git describe --tags --always 2>/dev/null || echo 'dev')"

# The base linuxdeploy tool (before its "qt" plugin even runs) does its own
# ELF dependency walk of usr/bin/basic256 to decide what to bundle -- unlike
# linuxdeploy-plugin-qt, it has no notion of $QMAKE, and Qt6 isn't
# system-installed/ldconfig-registered here (it's an aqtinstall tree), so
# without this it can't resolve libQt6*.so.6 at all (hit
# "Could not find dependency: libQt6Sql.so.6" before the qt plugin ever ran).
export LD_LIBRARY_PATH="${QT_DIR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"

echo "==> Running linuxdeploy (VERSION=${VERSION})"
# The libraries GTK is built on must come from the system: GTK, loaded by
# the theme plugin, uses whichever copy is first on the path, and one older
# than it was built for stops the plugin loading (Linux Mint 22.3 stayed
# light). linuxdeploy bundles them by itself, so keep them out of both passes
# and remove what the Qt plugin deploys regardless. Any distribution new
# enough for this binary has them at least as new as the build machine's.
GTK_STACK=('libglib-2.0.so*' 'libgobject-2.0.so*' 'libgio-2.0.so*' 'libgmodule-2.0.so*' 'libgthread-2.0.so*' 'libffi.so*' 'libpcre.so*' 'libpcre2-8.so*' 'libcairo.so*' 'libcairo-gobject.so*' 'libpango-1.0.so*' 'libpangocairo-1.0.so*' 'libpangoft2-1.0.so*' 'libgdk_pixbuf-2.0.so*' 'libpixman-1.so*' 'libthai.so*' 'libdatrie.so*')
GTK_EXCLUDES=()
for pat in "${GTK_STACK[@]}"; do GTK_EXCLUDES+=(--exclude-library "${pat}"); done

"${TOOLS_DIR}/linuxdeploy-${ARCH}.AppImage" \
    --appdir "${APPDIR}"                     \
    "${GTK_EXCLUDES[@]}"                     \
    --plugin qt

for pat in "${GTK_STACK[@]}"; do rm -f "${APPDIR}"/usr/lib/${pat}; done

# GTK platform theme, so the IDE follows the desktop's light or dark theme
# (AppRun asks for it). Added only after the Qt plugin has deployed: given the
# plugin, it would bundle GTK too, and GTK must come from the user's system.
# Qt's plugins already look for the Qt libraries in ../../lib.
mkdir -p "${APPDIR}/usr/plugins/platformthemes"
cp "${QT_PLUGIN_DIR}/platformthemes/libqgtk3.so" "${APPDIR}/usr/plugins/platformthemes/"

"${TOOLS_DIR}/linuxdeploy-${ARCH}.AppImage" \
    --appdir "${APPDIR}"                     \
    "${GTK_EXCLUDES[@]}"                     \
    --output appimage

# ── Rename output to expected artifact name ───────────────────────────────────
# linuxdeploy names the AppImage after the desktop Name + version + arch,
# e.g. "BASIC-256-2.1.0-x86_64.AppImage".  With the tools now in /tmp, the
# only *.AppImage in the workspace root is the one we just built.
for f in ./*.AppImage; do
    mv "${f}" "${ARTIFACT_NAME}.AppImage"
    echo "==> Created ${ARTIFACT_NAME}.AppImage"
    break
done

# ── Verify bundled Examples/ and Modules/math.kbs shipped in the AppImage ────
# linuxdeploy packages the staged AppDir as-is, but a silent loss here would
# ship an AppImage with no example programs or standard-library module.
# Extract the finished image and fail the build if either is absent.
echo "==> Verifying Examples/ and Modules/math.kbs inside ${ARTIFACT_NAME}.AppImage"
rm -rf squashfs-root
./"${ARTIFACT_NAME}.AppImage" --appimage-extract >/dev/null
if [ -z "$(find squashfs-root/usr/share/basic256/Examples -type f -name '*.kbs' 2>/dev/null | head -n1)" ]; then
    echo "ERROR: Examples/ missing or empty in ${ARTIFACT_NAME}.AppImage" >&2
    exit 1
fi
if [ ! -f squashfs-root/usr/bin/Modules/math.kbs ]; then
    echo "ERROR: Modules/math.kbs missing in ${ARTIFACT_NAME}.AppImage" >&2
    exit 1
fi
echo "==> Examples/ and Modules/math.kbs verified in ${ARTIFACT_NAME}.AppImage"
# GIF pictures (IMGLOAD, SPRITELOAD) need Qt's gif plugin; the CI TestSuite
# runs the unpackaged build, so only this notices an AppImage without it
if [ ! -f squashfs-root/usr/plugins/imageformats/libqgif.so ]; then
    echo "ERROR: usr/plugins/imageformats/libqgif.so (GIF pictures) missing in ${ARTIFACT_NAME}.AppImage" >&2
    exit 1
fi
if [ ! -f squashfs-root/usr/plugins/platformthemes/libqgtk3.so ]; then
    echo "ERROR: usr/plugins/platformthemes/libqgtk3.so missing in ${ARTIFACT_NAME}.AppImage" >&2
    exit 1
fi
if ls squashfs-root/usr/lib/libgtk-3.so* 1>/dev/null 2>&1; then
    echo "ERROR: GTK was bundled in ${ARTIFACT_NAME}.AppImage; the theme plugin must use the system's" >&2
    exit 1
fi
for pat in "${GTK_STACK[@]}"; do
    if ls squashfs-root/usr/lib/${pat} 1>/dev/null 2>&1; then
        echo "ERROR: ${pat} is bundled in ${ARTIFACT_NAME}.AppImage; it must come from the system" >&2
        exit 1
    fi
done
echo "==> GTK platform theme verified in ${ARTIFACT_NAME}.AppImage"
rm -rf squashfs-root
