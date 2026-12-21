#!/usr/bin/env bash
set -euo pipefail


        mkdir -p Basic256
        mkdir -p Basic256/lib
        mkdir -p Basic256/plugins/texttospeech
        mkdir -p Basic256/plugins/multimedia
        mkdir -p Basic256/plugins/imageformats
        
        cp build/basic256 Basic256/
        cp -r Examples Basic256/
        # the TestSuite has just run here and its MKDIR test leaves an empty
        # filegatesub behind, which it has no way to remove
        rm -rf TestSuite/filegatesub
        cp -r TestSuite Basic256/ || true
        # Bundled module library, beside the binary so include "math.kbs" resolves
        cp -r Modules Basic256/
        cp README.md Basic256/ || true
        cp Basic256-IDE.png Basic256-CLI.png Basic256-Web.png Basic256-Web_GraphicsOnly.png Basic256/ || true

        # Point at the aqtinstall-installed Qt6 tree (build_Linux_x86.sh exports
        # QT_DIR via $GITHUB_ENV; this is a fresh step so read it from there).
        export QT_PLUGIN_DIR="${QT_DIR:?QT_DIR not set - build_Linux_x86.sh must run first}/plugins"

        # Qt's official builds bundle a sqldrivers plugin for every backend
        # (Mimer, DB2, Firebird/ibase, MySQL, ODBC, PostgreSQL, SQLite)
        # regardless of whether that backend's proprietary/optional client
        # library is installed on this runner. BASIC256 only uses SQLite,
        # but linuxdeployqt's ldd trace aborts the *entire* build on any
        # plugin with an unresolved dependency (hit libqsqlmimer.so ->
        # libmimerapi.so first) -- so strip every driver but SQLite from
        # the Qt tree before deploying, instead of allowlisting failures
        # one linuxdeployqt run at a time.
        find "$QT_PLUGIN_DIR/sqldrivers" -name '*.so' ! -name 'libqsqlite.so' -delete 2>/dev/null || true

        # Manually grab the dynamic plugins that linuxdeployqt misses statically.
        # NOTE: Qt6 Multimedia plugins live under a "multimedia" plugin dir
        # (e.g. libffmpegmediaplugin.so) -- Qt5's "mediaservice"/"audio"
        # categories no longer exist, confirmed via linuxdeployqt's own
        # "plugin could not be found" warnings in the CI log.
        cp -r $QT_PLUGIN_DIR/texttospeech/*.so Basic256/plugins/texttospeech/ 2>/dev/null || true
        cp -r $QT_PLUGIN_DIR/multimedia/*.so Basic256/plugins/multimedia/ 2>/dev/null || true
        cp -r $QT_PLUGIN_DIR/imageformats/*.so Basic256/plugins/imageformats/ 2>/dev/null || true
        cp /usr/lib/x86_64-linux-gnu/libespeak-ng.so.* Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libspeechd.so.* Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libasound.so.* Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libpulse.so.* Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libpulse-simple.so.*  Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libpulse-mainloop-glib.so.* Basic256/lib/ || true
        cp /usr/lib/x86_64-linux-gnu/libpipewire-0.3.so.* Basic256/lib/ || true

        # GStreamer runtime libs
        GLIB="/usr/lib/x86_64-linux-gnu"
        cp $GLIB/libgstreamer-1.0.so.*        Basic256/lib/ || true
        cp $GLIB/libgstbase-1.0.so.*          Basic256/lib/ || true
        cp $GLIB/libgstaudio-1.0.so.*         Basic256/lib/ || true
        cp $GLIB/libgstpbutils-1.0.so.*       Basic256/lib/ || true
        mkdir -p Basic256/gstreamer-1.0
        GSTPLUG="/usr/lib/x86_64-linux-gnu/gstreamer-1.0"
        # Not libgstlibav: it links the system's FFmpeg 4.4, which would be
        # bundled with all its codecs and a second ICU (about 150 MB). Qt
        # Multimedia plays through its own FFmpeg (libffmpegmediaplugin.so).
        for p in libgstautodetect libgstaudioconvert libgstaudioresample \
          libgstplayback libgstalsa libgstpulseaudio libgstpipewire \
          libgstvolume libgstcoreelements \
          libgstwavparse libgstaudioparsers libgstmpegaudioparse \
          libgstmpg123 libgstogg libgstvorbis libgstisomp4; do
          cp "$GSTPLUG/${p}.so" Basic256/gstreamer-1.0/ 2>/dev/null || true
        done

        # Download linuxdeployqt asset into /tmp — NOT the workspace root.
        # This is a build tool, not a deliverable; downloading it to the
        # workspace would cause it to be swept up by the CI upload step's
        # "*.AppImage" glob alongside the actual BASIC256 AppImage.
        LDQT="/tmp/linuxdeployqt-continuous-x86_64.AppImage"
        wget -c -nv -O "${LDQT}" "https://github.com/probonopd/linuxdeployqt/releases/download/continuous/linuxdeployqt-continuous-x86_64.AppImage"
        chmod a+x "${LDQT}"
        
        # Force linuxdeployqt to trace dependencies for our manually copied plugins
        EXTRA_ARGS=""
        for plugin in Basic256/plugins/*/*.so; do
          if [ -f "$plugin" ]; then
            EXTRA_ARGS="$EXTRA_ARGS -executable=$plugin"
          fi
        done

        # Force linuxdeployqt to look at the aqtinstall-installed Qt6 tree
        export PATH="${QT_DIR}/bin:$PATH"
        
        # Run linuxdeployqt with the plugin arguments
        "${LDQT}" Basic256/basic256 \
          -bundle-non-qt-libs \
          -extra-plugins=texttospeech,multimedia,imageformats \
          --appimage-extract-and-run

        # IMGLOAD and SPRITELOAD read GIFs through Qt's gif plugin. The CI
        # TestSuite runs the unpackaged build, which finds Qt's own plugins,
        # so a package without it would only fail on a user's machine
        if [ ! -f Basic256/plugins/imageformats/libqgif.so ]; then
          echo "ERROR: plugins/imageformats/libqgif.so is missing from the package"; exit 1
        fi

        # Ensure the binary actually lives in Basic256/ alongside the libraries
        if [ ! -f "Basic256/basic256" ] && [ -f "build/basic256" ]; then
            cp build/basic256 Basic256/
        fi

        # GTK platform theme, so the IDE follows the desktop's light or dark
        # theme (run.sh asks for it). Copied only after linuxdeployqt has run:
        # given the plugin, it would bundle GTK itself, and GTK must come from
        # the user's system. Qt's plugins already look for Qt in ../../lib.
        mkdir -p Basic256/plugins/platformthemes
        cp "$QT_PLUGIN_DIR/platformthemes/libqgtk3.so" Basic256/plugins/platformthemes/
        if ls Basic256/lib/libgtk-3.so* 1>/dev/null 2>&1; then
          echo "ERROR: GTK was bundled; the theme plugin must use the system's"; exit 1
        fi
        # The libraries GTK is built on must come from the system as well:
        # GTK loads against whichever copy is first on the path, and a copy
        # older than the one it was built for stops the theme plugin loading
        # (Linux Mint 22.3 stayed light). linuxdeployqt bundles them by itself,
        # so remove them. Any distribution new enough for this binary has them
        # at least as new as the build machine's.
        GTK_STACK="libglib-2.0.so* libgobject-2.0.so* libgio-2.0.so* libgmodule-2.0.so* libgthread-2.0.so* libffi.so* libpcre.so* libpcre2-8.so* libcairo.so* libcairo-gobject.so* libpango-1.0.so* libpangocairo-1.0.so* libpangoft2-1.0.so* libgdk_pixbuf-2.0.so* libpixman-1.so* libthai.so* libdatrie.so*"
        for pat in $GTK_STACK; do rm -f Basic256/lib/$pat; done
        for pat in $GTK_STACK; do
          if ls Basic256/lib/$pat 1>/dev/null 2>&1; then
            echo "ERROR: $pat is bundled; it must come from the system"; exit 1
          fi
        done

        #Launcher script
        cat > Basic256/run.sh << 'EOF'
#!/bin/sh
DIR="$(cd "$(dirname "$0")" && pwd)"
export LD_LIBRARY_PATH="$DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$DIR/plugins"
export GST_PLUGIN_PATH="$DIR/gstreamer-1.0"
export GST_PLUGIN_SYSTEM_PATH=""
export GST_REGISTRY="$DIR/gstreamer-1.0/registry.bin"
# Qt reads the desktop's colours, light or dark, through a platform theme
# plugin. It picks the bundled GTK one by itself on GNOME-like desktops but
# not on others, such as labwc on the Raspberry Pi, so ask for it. A theme
# already set is kept only if this package carries its plugin: anything else
# cannot load here, and Raspberry Pi OS sets qt5ct, a Qt 5 plugin, for every
# session. Qt-based desktops (KDE, LXQt) are left to Qt's own choice.
case "${XDG_CURRENT_DESKTOP:-}" in
    *KDE*|*LXQt*|*LXQT*) ;;
    *) case "${QT_QPA_PLATFORMTHEME:-}" in
           gtk3) ;;
           *) export QT_QPA_PLATFORMTHEME=gtk3 ;;
       esac ;;
esac
exec "$DIR/basic256" "$@"
EOF
        chmod +x Basic256/run.sh

        # Compress everything into your final delivery asset
        tar -czf "${ARTIFACT_NAME}.tar.gz" Basic256/