#!/usr/bin/env bash
# Build Pineapple Notepad against the conda-forge Qt6 / kf6redist KF6 packages
# and package it as a self-contained .deb for the current architecture.
#
# The same script is used by CI and for local builds.  It downloads and
# unpacks the kf6redist release archive unless KF6REDIST_DIR points at an
# already-unpacked channel, then creates a conda environment, builds the app,
# and packages the result into deb/.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

QT_VERSION="${QT_VERSION:-6.12.1}"
KF6_VERSION="${KF6_VERSION:-6.33.0}"
KF6_RELEASE_TAG="${KF6_RELEASE_TAG:-kf6.${KF6_VERSION#6.}}"
BREEZE_VERSION="${BREEZE_VERSION:-6.8.4}"
SYSROOT_VERSION="${SYSROOT_VERSION:-2.28}"
CONDA_FORGE_CHANNEL="${CONDA_FORGE_CHANNEL:-https://conda.anaconda.org/conda-forge}"
KF6_RELEASES_URL="${KF6_RELEASES_URL:-https://github.com/BLumia/kf6redist/releases/download}"

case "$(uname -m)" in
    x86_64|amd64)
        PLATFORM="linux-64"
        DEB_ARCH="amd64"
        COMPILER_PREFIX="x86_64-conda-linux-gnu"
        GCC_PACKAGE="gxx_linux-64"
        SYSROOT_PACKAGE="sysroot_linux-64"
        ;;
    aarch64|arm64)
        PLATFORM="linux-aarch64"
        DEB_ARCH="arm64"
        COMPILER_PREFIX="aarch64-conda-linux-gnu"
        GCC_PACKAGE="gxx_linux-aarch64"
        SYSROOT_PACKAGE="sysroot_linux-aarch64"
        ;;
    *)
        echo "Unsupported architecture: $(uname -m)" >&2
        exit 1
        ;;
esac

KF6REDIST_DEFAULT_DIR="$ROOT/build_dependencies/kf6redist"
KF6REDIST_URL="${KF6REDIST_URL:-$KF6_RELEASES_URL/$KF6_RELEASE_TAG/${PLATFORM}-qt${QT_VERSION}.zip}"
WORK_DIR="${PN_CONDA_WORK_DIR:-$ROOT/build/linux-conda-$PLATFORM}"
ENV_DIR="$WORK_DIR/env"
BUILD_DIR="$WORK_DIR/build"
STAGE_DIR="$WORK_DIR/deb-root"
OUT_DIR="${PN_DEB_OUT_DIR:-$ROOT/deb}"
FONTS_CONF="$ROOT/dist/linux/fonts.conf"

CONDA_BIN="${CONDA_BIN:-}"
if [ -z "$CONDA_BIN" ]; then
    if [ -n "${CONDA_PREFIX:-}" ] && command -v conda >/dev/null 2>&1; then
        CONDA_BIN="$(command -v conda)"
    elif command -v micromamba >/dev/null 2>&1; then
        CONDA_BIN="$(command -v micromamba)"
    elif command -v conda >/dev/null 2>&1; then
        CONDA_BIN="$(command -v conda)"
    else
        echo "Neither micromamba nor conda found in PATH" >&2
        exit 1
    fi
fi

if [[ "$(basename "$CONDA_BIN")" == *micromamba* ]]; then
    export MAMBA_ROOT_PREFIX="${MAMBA_ROOT_PREFIX:-$WORK_DIR/mamba-root}"
fi
export CONDA_PKGS_DIRS="${CONDA_PKGS_DIRS:-$WORK_DIR/conda-pkgs}"

echo "==> Platform: $PLATFORM ($DEB_ARCH), Qt $QT_VERSION, KF6 $KF6_VERSION, Breeze $BREEZE_VERSION"

prepare_offline() {
    [ -f "$ROOT/dependencies.json" ] || return 0
    python3 - "$ROOT" <<'PY'
import hashlib
import json
import pathlib
import sys
import urllib.parse
import urllib.request

root = pathlib.Path(sys.argv[1])
offline = root / "offline"
offline.mkdir(exist_ok=True)

for dep in json.loads((root / "dependencies.json").read_text()):
    url = dep["url"]
    name = dep.get("dest-filename") or pathlib.PurePosixPath(
        urllib.parse.urlparse(url).path
    ).name
    dst = offline / name
    expected = dep["sha256"]

    def digest(path):
        h = hashlib.sha256()
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1024 * 1024), b""):
                h.update(chunk)
        return h.hexdigest()

    if dst.exists() and digest(dst) != expected:
        print(f"SHA256 mismatch for cached {name}; re-downloading", flush=True)
        dst.unlink()

    if not dst.exists():
        print(f"Downloading {name} ...", flush=True)
        tmp = dst.with_name(dst.name + ".part")
        if tmp.exists():
            tmp.unlink()
        with urllib.request.urlopen(url) as resp, open(tmp, "wb") as f:
            while True:
                chunk = resp.read(1024 * 1024)
                if not chunk:
                    break
                f.write(chunk)
        actual = digest(tmp)
        if actual != expected:
            tmp.unlink()
            raise SystemExit(f"SHA256 mismatch for {name}: {actual} != {expected}")
        tmp.replace(dst)
PY
}

ensure_kf6redist() {
    if [ -n "${KF6REDIST_DIR:-}" ]; then
        [ -f "$KF6REDIST_DIR/$PLATFORM/repodata.json" ] || {
            echo "KF6REDIST_DIR=$KF6REDIST_DIR does not contain $PLATFORM/repodata.json" >&2
            exit 1
        }
    else
        KF6REDIST_DIR="$KF6REDIST_DEFAULT_DIR"
        if [ ! -f "$KF6REDIST_DIR/$PLATFORM/repodata.json" ]; then
            mkdir -p "$ROOT/build_dependencies"
            local zip="$ROOT/build_dependencies/${PLATFORM}-qt${QT_VERSION}.zip"
            echo "==> Downloading $KF6REDIST_URL"
            curl -fL --retry 3 -o "$zip" "$KF6REDIST_URL"
            rm -rf "$KF6REDIST_DIR"
            mkdir -p "$KF6REDIST_DIR"
            unzip -q -o "$zip" -d "$KF6REDIST_DIR"
            rm -f "$zip"
        fi
    fi

    echo "==> kf6redist channel: $KF6REDIST_DIR"
    if [ -f "$KF6REDIST_DIR/SHA256SUMS-$PLATFORM" ]; then
        (cd "$KF6REDIST_DIR/$PLATFORM" &&
            sha256sum -c "../SHA256SUMS-$PLATFORM" >/dev/null)
    fi
}

ensure_conda_env() {
    local stamp_input stamp_file channel_sum
    stamp_file="$ENV_DIR/.pn-conda-env-stamp"
    channel_sum="$(sha256sum "$KF6REDIST_DIR/SHA256SUMS-$PLATFORM" | awk '{print $1}')"
    stamp_input="$PLATFORM|$QT_VERSION|$KF6_VERSION|$BREEZE_VERSION|$SYSROOT_VERSION|$channel_sum"

    if [ -d "$ENV_DIR/conda-meta" ] && [ -f "$stamp_file" ] && [ "$(cat "$stamp_file")" = "$stamp_input" ]; then
        echo "==> Reusing conda environment $ENV_DIR"
        return
    fi

    echo "==> Creating conda environment $ENV_DIR"
    mkdir -p "$WORK_DIR"
    rm -rf "$ENV_DIR"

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
        "$GCC_PACKAGE"
        "${SYSROOT_PACKAGE}=${SYSROOT_VERSION}"
    )

    "$CONDA_BIN" create -y -p "$ENV_DIR" --override-channels \
        -c "file://$KF6REDIST_DIR" -c "$CONDA_FORGE_CHANNEL" \
        "${packages[@]}"
    printf '%s' "$stamp_input" > "$stamp_file"
}

build_app() {
    echo "==> Configuring Pineapple Notepad"
    rm -rf "$BUILD_DIR"
    mkdir -p "$BUILD_DIR"

    "$ENV_DIR/bin/cmake" -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$ENV_DIR" \
        -DCMAKE_PREFIX_PATH="$ENV_DIR" \
        -DCMAKE_C_COMPILER="$ENV_DIR/bin/${COMPILER_PREFIX}-gcc" \
        -DCMAKE_CXX_COMPILER="$ENV_DIR/bin/${COMPILER_PREFIX}-g++" \
        -DCMAKE_C_FLAGS="-I$ENV_DIR/include" \
        -DCMAKE_CXX_FLAGS="-I$ENV_DIR/include" \
        -DCMAKE_FIND_ROOT_PATH="$ENV_DIR" \
        -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
        -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
        -DCMAKE_INSTALL_RPATH='$ORIGIN/../lib' \
        -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,$ENV_DIR/lib" \
        -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath-link,$ENV_DIR/lib" \
        -DCMAKE_INSTALL_LIBDIR=lib \
        -DKDE_INSTALL_USE_QT_SYS_PATHS=OFF \
        -DPython3_EXECUTABLE="$ENV_DIR/bin/python" \
        -DBUILD_TESTING=OFF

    echo "==> Building Pineapple Notepad"
    "$ENV_DIR/bin/cmake" --build "$BUILD_DIR" -j "${JOBS:-$(nproc)}"
    "$ENV_DIR/bin/cmake" --install "$BUILD_DIR"
}

declare -A COPIED=()
declare -A MISSING=()
ENV_LIB=""
APP_DIR=""

is_host_lib() {
    case "$1" in
        libc.so.6|libm.so.6|libpthread.so.0|libdl.so.2|librt.so.1|libresolv.so.2|libutil.so.1|libanl.so.1|ld-linux-x86-64.so.2|ld-linux-aarch64.so.1)
            return 0
            ;;
    esac
    return 1
}

collect_lib() {
    local soname="$1"
    [ -n "${COPIED[$soname]:-}" ] && return 0
    local src="$ENV_LIB/$soname"
    if [ ! -e "$src" ]; then
        MISSING[$soname]=1
        return 0
    fi
    COPIED[$soname]=1
    local real
    real="$(readlink -f "$src")"
    cp -a "$src" "$APP_DIR/lib/"
    if [ "$real" != "$src" ]; then
        cp -a "$real" "$APP_DIR/lib/"
    fi
    local dep
    while IFS= read -r dep; do
        is_host_lib "$dep" && continue
        collect_lib "$dep"
    done < <(LC_ALL=C "$READELF" -d "$real" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
}

package_deb() {
    local version arch max_glibc glibc_ver installed_kb out
    version="$(sed -n 's/^project(pineapple-notepad VERSION \([^ ]*\)).*/\1/p' "$ROOT/CMakeLists.txt")"
    version="${version:-2.1.1}"
    arch="$DEB_ARCH"
    out="$OUT_DIR/pineapple-notepad_${version}_${arch}.deb"

    ENV_LIB="$ENV_DIR/lib"
    APP_DIR="$STAGE_DIR/opt/pineapple-notepad"
    COPIED=()
    MISSING=()

    rm -rf "$STAGE_DIR"
    mkdir -p "$APP_DIR"/{bin,lib} "$STAGE_DIR/DEBIAN" "$STAGE_DIR/usr/bin" \
        "$STAGE_DIR/usr/share/applications" \
        "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps" \
        "$STAGE_DIR/usr/share/metainfo"

    echo "==> Staging runtime"
    install -Dm755 "$ENV_DIR/bin/pnotepad" "$APP_DIR/bin/pnotepad-bin"
    install -Dm644 "$FONTS_CONF" "$APP_DIR/etc/fonts/fonts.conf"

    PLUGIN_DIRS=(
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
    for d in "${PLUGIN_DIRS[@]}"; do
        [ -d "$ENV_DIR/$d" ] || continue
        mkdir -p "$APP_DIR/$(dirname "$d")"
        cp -a "$ENV_DIR/$d" "$APP_DIR/$d"
    done
    [ -d "$ENV_DIR/libexec/kf6" ] && mkdir -p "$APP_DIR/libexec" && cp -a "$ENV_DIR/libexec/kf6" "$APP_DIR/libexec/"

    echo "==> Resolving runtime ELF closure"
    local f dep
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        while IFS= read -r dep; do
            is_host_lib "$dep" && continue
            collect_lib "$dep"
        done < <(LC_ALL=C "$READELF" -d "$f" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
    done < <(find "$APP_DIR/bin" "$APP_DIR/lib" "$APP_DIR/libexec" -type f -print0 2>/dev/null || true)

    if [ "${#MISSING[@]}" -gt 0 ]; then
        echo "Missing runtime libraries in $ENV_DIR/lib: ${!MISSING[*]}" >&2
        exit 1
    fi

    "$PATCHELF" --set-rpath '$ORIGIN/../lib' "$APP_DIR/bin/pnotepad-bin"
    for lib in "$APP_DIR/lib/libscintilla-qt.so" "$APP_DIR/lib/liblexilla.so"; do
        [ -e "$lib" ] && "$PATCHELF" --set-rpath '$ORIGIN' "$lib"
    done
    local abs_rpath=0
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        if LC_ALL=C "$READELF" -d "$f" 2>/dev/null \
            | grep -E 'RPATH|RUNPATH' | grep -Fq "$ROOT"; then
            echo "Absolute build path remains in staged ELF RPATH: $f" >&2
            abs_rpath=1
        fi
    done < <(find "$APP_DIR" -type f -print0)
    if [ "$abs_rpath" -ne 0 ]; then
        exit 1
    fi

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

    echo "==> Stripping ELF files"
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        "$STRIP" --strip-unneeded "$f" 2>/dev/null || true
    done < <(find "$APP_DIR" -type f -print0)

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
    sed 's|^Exec=pnotepad|Exec=/opt/pineapple-notepad/bin/pnotepad|' \
        "$ENV_DIR/share/applications/net.blumia.pineapple-notepad.desktop" \
        > "$STAGE_DIR/usr/share/applications/net.blumia.pineapple-notepad.desktop"
    cp -a "$ENV_DIR/share/icons/hicolor/scalable/apps/net.blumia.pineapple-notepad.svg" \
        "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps/"
    cp -a "$ENV_DIR/share/metainfo/net.blumia.pineapple-notepad.metainfo.xml" \
        "$STAGE_DIR/usr/share/metainfo/"
    ln -sfn /opt/pineapple-notepad/bin/pnotepad "$STAGE_DIR/usr/bin/pnotepad"

    echo "==> Computing glibc requirement"
    max_glibc="$(
        find "$APP_DIR" -type f -print0 \
        | xargs -0 -r file \
        | awk -F: '/ELF/{print $1}' \
        | while IFS= read -r f; do
            LC_ALL=C "$READELF" --version-info "$f" 2>/dev/null
        done \
        | grep -oE 'GLIBC_[0-9][0-9.]*' \
        | sort -Vu | tail -n1
    )"
    [ -n "$max_glibc" ] || max_glibc="GLIBC_2.28"
    glibc_ver="${max_glibc#GLIBC_}"
    echo "    max glibc symbol: $max_glibc"

    installed_kb="$(du -sk "$STAGE_DIR" | awk '{print $1}')"
    cat > "$STAGE_DIR/DEBIAN/control" <<EOF
Package: pineapple-notepad
Version: $version
Section: editors
Priority: optional
Architecture: $arch
Depends: libc6 (>= $glibc_ver)
Installed-Size: $installed_kb
Maintainer: Gary Wang <https://github.com/BLumia/pineapple-notepad/issues/>
Homepage: https://github.com/BLumia/pineapple-notepad
Description: A Scintilla-based text editor
 Pineapple Notepad is a cross-platform text editor built with Qt 6,
 KDE Frameworks 6 and Scintilla.
EOF

    cat > "$STAGE_DIR/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
fi
exit 0
EOF
    chmod 755 "$STAGE_DIR/DEBIAN/postinst"

    (
        cd "$STAGE_DIR"
        find . -type f ! -path './DEBIAN/*' -printf '%P\0' | sort -z | xargs -0 -r md5sum
    ) > "$STAGE_DIR/DEBIAN/md5sums"

    mkdir -p "$OUT_DIR"
    rm -f "$out"
    dpkg-deb --build --root-owner-group "$STAGE_DIR" "$out" >/dev/null
    echo "==> Built $out"
    ls -lh "$out"
    du -sh "$APP_DIR"
}

smoke_test() {
    local smoke_home="$WORK_DIR/smoke-home"
    rm -rf "$smoke_home"
    mkdir -p "$smoke_home"
    echo "==> Smoke test"
    env -i HOME="$smoke_home" PATH=/usr/bin:/bin LANG=C.UTF-8 \
        QT_QPA_PLATFORM=offscreen "$APP_DIR/bin/pnotepad" --version
    rm -rf "$smoke_home"
}

prepare_offline
ensure_kf6redist
ensure_conda_env

export PATH="$ENV_DIR/bin:$PATH"
export CMAKE_PREFIX_PATH="$ENV_DIR"
export LD_LIBRARY_PATH="$ENV_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PKG_CONFIG_LIBDIR="$ENV_DIR/lib/pkgconfig:$ENV_DIR/share/pkgconfig"
export PKG_CONFIG_PATH="$PKG_CONFIG_LIBDIR"

READELF="$(command -v "${COMPILER_PREFIX}-readelf" || command -v readelf)"
STRIP="$(command -v "${COMPILER_PREFIX}-strip" || command -v strip)"
PATCHELF="$ENV_DIR/bin/patchelf"

build_app
package_deb
smoke_test
