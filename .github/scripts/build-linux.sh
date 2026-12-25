#!/usr/bin/env bash
# Build Pineapple Notepad against the conda-forge Qt6 / kf6redist KF6 packages
# and package it as a self-contained .deb for the current architecture.
#
# The same script is used by CI and for local builds.  It downloads and
# unpacks the kf6redist release archive unless KF6REDIST_DIR points at an
# already-unpacked channel, then creates a conda environment, builds the app,
# and packages the result into deb/.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
# shellcheck source=buildutils.sh
source "$SCRIPT_DIR/buildutils.sh"

QT_VERSION="${QT_VERSION:-6.12.1}"
KF6_VERSION="${KF6_VERSION:-6.33.0}"
KF6_RELEASE_TAG="${KF6_RELEASE_TAG:-kf6.${KF6_VERSION#6.}}"
BREEZE_VERSION="${BREEZE_VERSION:-6.8.4}"
SYSROOT_VERSION="${SYSROOT_VERSION:-2.28}"
CONDA_FORGE_CHANNEL="${CONDA_FORGE_CHANNEL:-https://conda.anaconda.org/conda-forge}"
KF6_RELEASES_URL="${KF6_RELEASES_URL:-https://github.com/BLumia/kf6redist/releases/download}"

APP_NAME="pineapple-notepad"
APP_ID="net.blumia.pineapple-notepad"
EXEC_NAME="pnotepad"
INSTALL_DIR="/opt/pineapple-notepad"
FONTS_CONF="$ROOT/dist/linux/fonts.conf"

detect_conda_platform

WORK_DIR="${PN_CONDA_WORK_DIR:-$ROOT/build/linux-conda-$CONDA_PLATFORM}"
ENV_DIR="$WORK_DIR/env"
BUILD_DIR="$WORK_DIR/build"
STAGE_DIR="$WORK_DIR/deb-root"
OUT_DIR="${PN_DEB_OUT_DIR:-$ROOT/deb}"
APP_DIR="$STAGE_DIR$INSTALL_DIR"

init_conda_tool "$WORK_DIR"

echo "==> Platform: $CONDA_PLATFORM ($DEB_ARCH), Qt $QT_VERSION, KF6 $KF6_VERSION, Breeze $BREEZE_VERSION"

ensure_conda_environment() {
    local channel_sum stamp_input
    channel_sum="$(sha256sum "$KF6REDIST_DIR/SHA256SUMS-$CONDA_PLATFORM" | awk '{print $1}')"
    stamp_input="$CONDA_PLATFORM|$QT_VERSION|$KF6_VERSION|$BREEZE_VERSION|$SYSROOT_VERSION|$channel_sum"

    local packages=(
        "qt6-main=${QT_VERSION}"
        "kf6-extra-cmake-modules=${KF6_VERSION}"
        "kf6-kxmlgui=${KF6_VERSION}"
        "kf6-kconfigwidgets=${KF6_VERSION}"
        "kf6-kcoreaddons=${KF6_VERSION}"
        "kf6-kcodecs=${KF6_VERSION}"
        "kf6-ki18n=${KF6_VERSION}"
        "kf6-kiconthemes=${KF6_VERSION}"
        "kf6-kwidgetsaddons=${KF6_VERSION}"
        "kf6-syntax-highlighting=${KF6_VERSION}"
        "kf6-sonnet=${KF6_VERSION}"
        "breeze-style=${BREEZE_VERSION}"
        "cmake"
        "ninja"
        "pkg-config"
        "python=3.11"
        "gettext"
        "patchelf"
        "$CONDA_GCC_PACKAGE"
        "${CONDA_SYSROOT_PACKAGE}=${SYSROOT_VERSION}"
    )

    ensure_conda_env "$ENV_DIR" "$KF6REDIST_DIR" "$CONDA_FORGE_CHANNEL" \
        "$stamp_input" "${packages[@]}"
}

build_app() {
    run_cmake_build "$ROOT" "$BUILD_DIR" "$ENV_DIR" "$ENV_DIR" "$CONDA_COMPILER_PREFIX" \
        -DKDE_INSTALL_USE_QT_SYS_PATHS=OFF \
        -DPython3_EXECUTABLE="$ENV_DIR/bin/python" \
        -DBUILD_TESTING=OFF
}

package_deb() {
    local version max_glibc glibc_ver installed_kb out
    version="$(sed -n 's/^project(pineapple-notepad VERSION \([^ ]*\)).*/\1/p' "$ROOT/CMakeLists.txt")"
    version="${version:-2.1.1}"
    out="$OUT_DIR/${APP_NAME}_${version}_${DEB_ARCH}.deb"

    rm -rf "$STAGE_DIR"
    mkdir -p "$APP_DIR"/{bin,lib} "$STAGE_DIR/DEBIAN" "$STAGE_DIR/usr/bin" \
        "$STAGE_DIR/usr/share/applications" \
        "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps" \
        "$STAGE_DIR/usr/share/metainfo"

    echo "==> Staging runtime"
    install -Dm755 "$ENV_DIR/bin/$EXEC_NAME" "$APP_DIR/bin/${EXEC_NAME}-bin"
    deb_install_fonts_conf "$APP_DIR" "$FONTS_CONF"

    local plugin_dirs=(
        lib/qt6/plugins/platforms
        lib/qt6/plugins/platformthemes
        lib/qt6/plugins/platforminputcontexts
        lib/qt6/plugins/iconengines
        lib/qt6/plugins/imageformats
        lib/qt6/plugins/styles
        lib/qt6/plugins/xcbglintegrations
        lib/qt6/plugins/wayland-decoration-client
        lib/qt6/plugins/wayland-graphics-integration-client
        lib/qt6/plugins/wayland-shell-integration
        lib/qt6/plugins/networkinformation
        lib/qt6/plugins/tls
        lib/qt6/plugins/printsupport
        lib/qt6/plugins/kf6/sonnet
        lib/qt6/plugins/kf6/kwindowsystem
        lib/plugins/styles
        lib/plugins/kiconthemes6
    )
    local d
    for d in "${plugin_dirs[@]}"; do
        [ -d "$ENV_DIR/$d" ] || continue
        mkdir -p "$APP_DIR/$(dirname "$d")"
        cp -a "$ENV_DIR/$d" "$APP_DIR/$d"
    done
    [ -d "$ENV_DIR/libexec/kf6" ] && mkdir -p "$APP_DIR/libexec" && cp -a "$ENV_DIR/libexec/kf6" "$APP_DIR/libexec/"

    echo "==> Resolving runtime ELF closure"
    collect_elf_closure "$APP_DIR" "$ENV_DIR" "$READELF"

    echo "==> Fixing ELF RPATHs"
    sanitize_elf_rpaths "$APP_DIR" "$ROOT" "$PATCHELF" "$READELF"
    assert_no_build_rpaths "$APP_DIR" "$ROOT" "$READELF"

    echo "==> Copying runtime data"
    mkdir -p "$APP_DIR/share"
    for d in icons kf6 color-schemes kstyle qlogging-categories6 dbus-1 mime hicolor plasma; do
        [ -e "$ENV_DIR/share/$d" ] && cp -a "$ENV_DIR/share/$d" "$APP_DIR/share/"
    done

    mkdir -p "$APP_DIR/share/locale"
    for lang in zh_CN en en_GB; do
        [ -d "$ENV_DIR/share/locale/$lang" ] && cp -a "$ENV_DIR/share/locale/$lang" "$APP_DIR/share/locale/"
    done

    mkdir -p "$APP_DIR/share/qt6/translations"
    if [ -d "$ENV_DIR/share/qt6/translations" ]; then
        find "$ENV_DIR/share/qt6/translations" -maxdepth 1 -type f -name '*zh_CN*' \
            -exec cp -a {} "$APP_DIR/share/qt6/translations/" \;
    fi

    mkdir -p "$APP_DIR/share/hunspell"
    for d in /usr/share/hunspell "$ENV_DIR/share/hunspell"; do
        [ -d "$d" ] && cp -a "$d"/en_US.* "$APP_DIR/share/hunspell/" 2>/dev/null || true
    done

    strip_elf_files "$APP_DIR" "$STRIP"

    echo "==> Patching embedded libxcb-cursor cursor paths"
    patch_libxcb_cursor_paths "$APP_DIR" "$PYTHON"

    echo "==> Creating launcher wrapper"
    cat > "$APP_DIR/bin/pnotepad" <<'EOF'
#!/bin/bash
set -e
SELF="$(readlink -f "$0")"
APP_DIR="$(cd "$(dirname "$SELF")/.." && pwd)"
export LD_LIBRARY_PATH="$APP_DIR/lib:$APP_DIR/lib/qt6/plugins:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="$APP_DIR/lib/qt6/plugins:$APP_DIR/lib/plugins:${QT_PLUGIN_PATH:-}"
export QML2_IMPORT_PATH="$APP_DIR/lib/qml:$APP_DIR/lib/qt6/qml:${QML2_IMPORT_PATH:-}"
export FONTCONFIG_FILE="$APP_DIR/etc/fonts/fonts.conf"
export FONTCONFIG_PATH="$APP_DIR/etc/fonts"
# Prefer Wayland, but let Qt fall back to XWayland/X11 when the session's
# Wayland integration is unusable. An explicit non-wayland override is kept.
case "${QT_QPA_PLATFORM:-}" in
    ""|wayland) export QT_QPA_PLATFORM="wayland;xcb" ;;
esac
export XDG_DATA_DIRS="$APP_DIR/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
export KDEDIRS="$APP_DIR:${KDEDIRS:-}"
export PATH="$APP_DIR/bin:$PATH"
exec "$APP_DIR/bin/pnotepad-bin" "$@"
EOF
    chmod +x "$APP_DIR/bin/pnotepad"

    echo "==> Installing desktop integration"
    deb_install_desktop_integration "$STAGE_DIR" "$ENV_DIR" "$INSTALL_DIR" "$APP_ID" "$EXEC_NAME"

    echo "==> Computing glibc requirement"
    max_glibc="$(compute_max_glibc "$APP_DIR" "$READELF")"
    [ -n "$max_glibc" ] || max_glibc="GLIBC_2.28"
    glibc_ver="${max_glibc#GLIBC_}"
    echo "    max glibc symbol: $max_glibc"

    installed_kb="$(du -sk "$STAGE_DIR" | awk '{print $1}')"
    cat > "$STAGE_DIR/DEBIAN/control" <<EOF
Package: $APP_NAME
Version: $version
Section: editors
Priority: optional
Architecture: $DEB_ARCH
Depends: libc6 (>= $glibc_ver)
Installed-Size: $installed_kb
Maintainer: Gary Wang <https://github.com/BLumia/pineapple-notepad/issues/>
Homepage: https://github.com/BLumia/pineapple-notepad
Description: A Scintilla-based text editor
 Pineapple Notepad is a cross-platform text editor built with Qt 6,
 KDE Frameworks 6 and Scintilla.
EOF

    deb_write_standard_postinst "$STAGE_DIR"
    deb_generate_md5sums "$STAGE_DIR"
    deb_build "$STAGE_DIR" "$out"
    du -sh "$APP_DIR"
}

prepare_offline_dependencies "$ROOT"
ensure_kf6redist "$ROOT" "$CONDA_PLATFORM" "$QT_VERSION" "$KF6_RELEASE_TAG" "$KF6_RELEASES_URL"
ensure_conda_environment
activate_conda_env "$ENV_DIR"

READELF="$(command -v "${CONDA_COMPILER_PREFIX}-readelf" || command -v readelf)"
STRIP="$(command -v "${CONDA_COMPILER_PREFIX}-strip" || command -v strip)"
PATCHELF="$ENV_DIR/bin/patchelf"
PYTHON="$ENV_DIR/bin/python"

build_app
package_deb
smoke_test_offscreen "$APP_DIR" "$EXEC_NAME" --version
