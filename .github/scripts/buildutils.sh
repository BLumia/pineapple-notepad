# shellcheck shell=bash
# Shared helpers for building Qt/KF6 applications with conda packages from
# kf6redist and packaging them as self-contained .deb files.
#
# This file is meant to be sourced by a project-specific build script (for
# example .github/scripts/build-linux.sh).  Callers are expected to enable
# `set -euo pipefail`.

# Detect the current host architecture and populate the conda/deb variables
# used by the rest of this file:
#   CONDA_PLATFORM          linux-64 or linux-aarch64
#   DEB_ARCH                amd64 or arm64
#   CONDA_COMPILER_PREFIX   x86_64-conda-linux-gnu or aarch64-conda-linux-gnu
#   CONDA_GCC_PACKAGE       gxx_linux-64 or gxx_linux-aarch64
#   CONDA_SYSROOT_PACKAGE   sysroot_linux-64 or sysroot_linux-aarch64
detect_conda_platform() {
    case "$(uname -m)" in
        x86_64|amd64)
            CONDA_PLATFORM="linux-64"
            DEB_ARCH="amd64"
            CONDA_COMPILER_PREFIX="x86_64-conda-linux-gnu"
            CONDA_GCC_PACKAGE="gxx_linux-64"
            CONDA_SYSROOT_PACKAGE="sysroot_linux-64"
            ;;
        aarch64|arm64)
            CONDA_PLATFORM="linux-aarch64"
            DEB_ARCH="arm64"
            CONDA_COMPILER_PREFIX="aarch64-conda-linux-gnu"
            CONDA_GCC_PACKAGE="gxx_linux-aarch64"
            CONDA_SYSROOT_PACKAGE="sysroot_linux-aarch64"
            ;;
        *)
            echo "Unsupported architecture: $(uname -m)" >&2
            return 1
            ;;
    esac
}

# Populate <root>/offline with the archives listed in <root>/dependencies.json,
# downloading missing or corrupt archives and verifying their sha256.  If the
# project has no dependencies.json this is a no-op.
prepare_offline_dependencies() {
    local root="$1"
    [ -f "$root/dependencies.json" ] || return 0
    python3 - "$root" <<'PY'
import hashlib
import json
import pathlib
import sys
import urllib.parse
import urllib.request

root = pathlib.Path(sys.argv[1])
offline = root / "offline"
offline.mkdir(exist_ok=True)

def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

for dep in json.loads((root / "dependencies.json").read_text()):
    url = dep["url"]
    name = dep.get("dest-filename") or pathlib.PurePosixPath(
        urllib.parse.urlparse(url).path
    ).name
    dst = offline / name
    expected = dep["sha256"]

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

# Locate conda/micromamba and default its writable cache directories under
# <work_dir>.  Sets CONDA_BIN and exports MAMBA_ROOT_PREFIX (for micromamba)
# and CONDA_PKGS_DIRS (unless the caller already set them).
init_conda_tool() {
    local work_dir="$1"

    if [ -z "${CONDA_BIN:-}" ]; then
        if [ -n "${CONDA_PREFIX:-}" ] && command -v conda >/dev/null 2>&1; then
            CONDA_BIN="$(command -v conda)"
        elif command -v micromamba >/dev/null 2>&1; then
            CONDA_BIN="$(command -v micromamba)"
        elif command -v conda >/dev/null 2>&1; then
            CONDA_BIN="$(command -v conda)"
        else
            echo "Neither micromamba nor conda found in PATH" >&2
            return 1
        fi
    fi

    if [[ "$(basename "$CONDA_BIN")" == *micromamba* ]]; then
        export MAMBA_ROOT_PREFIX="${MAMBA_ROOT_PREFIX:-$work_dir/mamba-root}"
    fi
    export CONDA_PKGS_DIRS="${CONDA_PKGS_DIRS:-$work_dir/conda-pkgs}"
}

# Ensure KF6REDIST_DIR points at an unpacked kf6redist conda channel.
# When KF6REDIST_DIR is not already set, download the release archive to
# <root>/build_dependencies and unpack it there.  KF6REDIST_URL overrides the
# default release download URL.  The channel's SHA256SUMS-<platform> file is
# verified when present.
ensure_kf6redist() {
    local root="$1"
    local platform="$2"
    local qt_version="$3"
    local release_tag="$4"
    local releases_url="$5"
    local default_dir="$root/build_dependencies/kf6redist"
    local url="${KF6REDIST_URL:-$releases_url/$release_tag/${platform}-qt${qt_version}.zip}"

    if [ -n "${KF6REDIST_DIR:-}" ]; then
        [ -f "$KF6REDIST_DIR/$platform/repodata.json" ] || {
            echo "KF6REDIST_DIR=$KF6REDIST_DIR does not contain $platform/repodata.json" >&2
            return 1
        }
    else
        KF6REDIST_DIR="$default_dir"
        if [ ! -f "$KF6REDIST_DIR/$platform/repodata.json" ]; then
            mkdir -p "$root/build_dependencies"
            local zip="$root/build_dependencies/${platform}-qt${qt_version}.zip"
            echo "==> Downloading $url"
            curl -fL --retry 3 -o "$zip" "$url"
            rm -rf "$KF6REDIST_DIR"
            mkdir -p "$KF6REDIST_DIR"
            unzip -q -o "$zip" -d "$KF6REDIST_DIR"
            rm -f "$zip"
        fi
    fi

    echo "==> kf6redist channel: $KF6REDIST_DIR"
    if [ -f "$KF6REDIST_DIR/SHA256SUMS-$platform" ]; then
        (cd "$KF6REDIST_DIR/$platform" &&
            sha256sum -c "../SHA256SUMS-$platform" >/dev/null)
    fi
    export KF6REDIST_DIR
}

# Create or reuse a conda environment at <env_dir> from a local kf6redist
# channel plus conda-forge.
# Arguments: env_dir channel_dir forge_channel stamp_input package_spec...
# The environment is recreated when stamp_input changes.
ensure_conda_env() {
    local env_dir="$1"
    local channel_dir="$2"
    local forge_channel="$3"
    local stamp_input="$4"
    shift 4

    local stamp_file="$env_dir/.conda-env-stamp"
    if [ -d "$env_dir/conda-meta" ] && [ -f "$stamp_file" ] && [ "$(cat "$stamp_file")" = "$stamp_input" ]; then
        echo "==> Reusing conda environment $env_dir"
        return 0
    fi

    echo "==> Creating conda environment $env_dir"
    mkdir -p "$(dirname "$env_dir")"
    rm -rf "$env_dir"

    "$CONDA_BIN" create -y -p "$env_dir" --override-channels \
        -c "file://$channel_dir" -c "$forge_channel" "$@"
    printf '%s' "$stamp_input" > "$stamp_file"
}

# Export the tool/library paths from a conda environment into the current
# shell so cmake, the compiler, pkg-config and the built application can use
# it.
activate_conda_env() {
    local env_dir="$1"
    export PATH="$env_dir/bin:$PATH"
    export CMAKE_PREFIX_PATH="$env_dir"
    export LD_LIBRARY_PATH="$env_dir/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export PKG_CONFIG_LIBDIR="$env_dir/lib/pkgconfig:$env_dir/share/pkgconfig"
    export PKG_CONFIG_PATH="$PKG_CONFIG_LIBDIR"
}

# Configure, build and install a CMake project in a conda environment.
# Arguments: source_dir build_dir install_prefix env_dir compiler_prefix [cmake_args...]
# The build directory is recreated on every run.
run_cmake_build() {
    local source_dir="$1"
    local build_dir="$2"
    local install_prefix="$3"
    local env_dir="$4"
    local compiler_prefix="$5"
    shift 5

    echo "==> Configuring $source_dir"
    rm -rf "$build_dir"
    mkdir -p "$build_dir"

    "$env_dir/bin/cmake" -S "$source_dir" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$install_prefix" \
        -DCMAKE_PREFIX_PATH="$env_dir" \
        -DCMAKE_C_COMPILER="$env_dir/bin/${compiler_prefix}-gcc" \
        -DCMAKE_CXX_COMPILER="$env_dir/bin/${compiler_prefix}-g++" \
        -DCMAKE_C_FLAGS="-I$env_dir/include" \
        -DCMAKE_CXX_FLAGS="-I$env_dir/include" \
        -DCMAKE_FIND_ROOT_PATH="$env_dir" \
        -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
        -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
        -DCMAKE_INSTALL_RPATH='$ORIGIN/../lib' \
        -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,$env_dir/lib" \
        -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath-link,$env_dir/lib" \
        -DCMAKE_INSTALL_LIBDIR=lib \
        "$@"

    echo "==> Building in $build_dir"
    "$env_dir/bin/cmake" --build "$build_dir" -j "${JOBS:-$(nproc)}"

    echo "==> Installing into $install_prefix"
    "$env_dir/bin/cmake" --install "$build_dir"
}

is_glibc_host_lib() {
    case "$1" in
        libc.so.6|libm.so.6|libpthread.so.0|libdl.so.2|librt.so.1|libresolv.so.2|libutil.so.1|libanl.so.1|ld-linux-x86-64.so.2|ld-linux-aarch64.so.1)
            return 0
            ;;
    esac
    return 1
}

# Copy the transitive ELF dependency closure of everything under
# <app_dir>/bin, <app_dir>/lib and <app_dir>/libexec from <env_dir>/lib into
# <app_dir>/lib.  Fails if a non-glibc dependency is missing from env_dir/lib.
collect_elf_closure() {
    local app_dir="$1"
    local env_dir="$2"
    local readelf="$3"
    local env_lib="$env_dir/lib"

    local -A copied=()
    local -A missing=()

    collect_lib() {
        local soname="$1"
        [ -n "${copied[$soname]:-}" ] && return 0
        local src="$env_lib/$soname"
        if [ ! -e "$src" ]; then
            missing[$soname]=1
            return 0
        fi
        copied[$soname]=1
        local real
        real="$(readlink -f "$src")"
        cp -a "$src" "$app_dir/lib/"
        if [ "$real" != "$src" ]; then
            cp -a "$real" "$app_dir/lib/"
        fi
        local dep
        while IFS= read -r dep; do
            is_glibc_host_lib "$dep" && continue
            collect_lib "$dep"
        done < <(LC_ALL=C "$readelf" -d "$real" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
    }

    local search_paths=()
    local d
    for d in "$app_dir/bin" "$app_dir/lib" "$app_dir/libexec"; do
        [ -d "$d" ] && search_paths+=("$d")
    done

    local f dep
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        while IFS= read -r dep; do
            is_glibc_host_lib "$dep" && continue
            collect_lib "$dep"
        done < <(LC_ALL=C "$readelf" -d "$f" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
    done < <(find "${search_paths[@]}" -type f -print0)

    if [ "${#missing[@]}" -gt 0 ]; then
        echo "Missing runtime libraries in $env_lib: ${!missing[*]}" >&2
        return 1
    fi
}

# Rewrite RPATH/RUNPATH entries that still contain <forbidden_prefix> (e.g. the
# build-time conda prefix) to relocatable $ORIGIN-relative paths pointing at the
# staged lib directory.
sanitize_elf_rpaths() {
    local app_dir="$1"
    local forbidden_prefix="$2"
    local patchelf="$3"
    local readelf="$4"

    local f rpath dir rel new_rpath
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        rpath="$(LC_ALL=C "$readelf" -d "$f" 2>/dev/null \
            | sed -n 's/.*\(RPATH\|RUNPATH\).*\[\(.*\)\]/\2/p')"
        [ -n "$rpath" ] || continue
        if printf '%s\n' "$rpath" | grep -Fq "$forbidden_prefix"; then
            dir="$(dirname "$f")"
            rel="$(realpath -m --relative-to="$dir" "$app_dir/lib")"
            if [ "$rel" = "." ]; then
                new_rpath='$ORIGIN'
            else
                new_rpath="\$ORIGIN:\$ORIGIN/$rel"
            fi
            "$patchelf" --set-rpath "$new_rpath" "$f"
        fi
    done < <(find "$app_dir" -type f -print0)
}

# Fail if any staged ELF still contains <forbidden_prefix> in its RPATH/RUNPATH.
assert_no_build_rpaths() {
    local app_dir="$1"
    local forbidden_prefix="$2"
    local readelf="$3"

    local bad=0 f
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        if LC_ALL=C "$readelf" -d "$f" 2>/dev/null \
            | grep -E 'RPATH|RUNPATH' | grep -Fq "$forbidden_prefix"; then
            echo "Absolute build path remains in ELF RPATH: $f" >&2
            bad=1
        fi
    done < <(find "$app_dir" -type f -print0)
    [ "$bad" -eq 0 ]
}

strip_elf_files() {
    local app_dir="$1"
    local strip="$2"
    local f
    while IFS= read -r -d '' f; do
        file -b "$f" | grep -q '^ELF' || continue
        "$strip" --strip-unneeded "$f" 2>/dev/null || true
    done < <(find "$app_dir" -type f -print0)
}

# Rewrite the cursor theme search path embedded in libxcb-cursor.
#
# conda's libxcb-cursor is built with the conda environment prefix in its
# default XCURSOR_PATH. conda rewrites that prefix when creating the build
# environment, but the path does not exist once the runtime is staged into the
# install prefix (and /usr/share/icons is missing from the list), so the
# bundled library falls back to the core X11 font cursor. Replace the embedded
# list with the standard user and system icon directories.
# Arguments: app_dir python
patch_libxcb_cursor_paths() {
    local app_dir="$1"
    local python="$2"

    local f found=0
    for f in "$app_dir"/lib/libxcb-cursor.so*; do
        [ -f "$f" ] && [ ! -L "$f" ] || continue
        found=1
        "$python" - "$f" <<'PY'
import sys

path = sys.argv[1]
with open(path, "rb") as stream:
    data = stream.read()

prefix = b"~/.local/share/icons:~/.icons:"
candidates = (
    b"~/.local/share/icons:~/.icons:/usr/local/share/icons:/usr/share/icons:/usr/share/pixmaps",
    b"~/.local/share/icons:~/.icons:/usr/share/icons:/usr/share/pixmaps",
    b"~/.icons:/usr/share/icons:/usr/share/pixmaps",
)
offset = 0
replaced = 0
while True:
    start = data.find(prefix, offset)
    if start < 0:
        break
    end = data.find(b"\0", start)
    if end < 0:
        sys.exit("unterminated cursor path string in " + path)
    old = data[start:end]
    if b"/share/icons" not in old or b"/share/pixmaps" not in old:
        offset = end + 1
        continue
    replacement = next((c for c in candidates if len(c) <= len(old)), None)
    if replacement is None:
        sys.exit("cursor path replacement does not fit in " + path)
    data = data[:start] + replacement + b"\0" * (len(old) - len(replacement)) + data[end:]
    replaced += 1
    offset = start + len(old) + 1

if replaced == 0:
    print("warning: no embedded cursor path found in " + path, file=sys.stderr)
else:
    with open(path, "wb") as stream:
        stream.write(data)
    print("    patched embedded XCURSOR_PATH in " + path)
PY
    done
    if [ "$found" -eq 0 ]; then
        echo "warning: libxcb-cursor not found in $app_dir/lib" >&2
    fi
}

# Print the highest GLIBC_* symbol version referenced by the staged ELF files.
compute_max_glibc() {
    local app_dir="$1"
    local readelf="$2"
    find "$app_dir" -type f -print0 \
        | xargs -0 -r file \
        | awk -F: '/ELF/{print $1}' \
        | while IFS= read -r f; do
            LC_ALL=C "$readelf" --version-info "$f" 2>/dev/null
        done \
        | { grep -oE 'GLIBC_[0-9][0-9.]*' || true; } \
        | sort -Vu | tail -n1
}

deb_install_fonts_conf() {
    local app_dir="$1"
    local fonts_conf="$2"
    install -Dm644 "$fonts_conf" "$app_dir/etc/fonts/fonts.conf"
}

# Install desktop entry, icon, AppStream metadata and /usr/bin symlink into a
# deb staging tree.  Sources are taken from <env_dir>/share, where CMake
# installed them.
# Arguments: stage_dir env_dir install_dir app_id exec_name
#   app_id:   e.g. net.blumia.pineapple-notepad
#   install_dir: e.g. /opt/pineapple-notepad
deb_install_desktop_integration() {
    local stage_dir="$1"
    local env_dir="$2"
    local install_dir="$3"
    local app_id="$4"
    local exec_name="$5"

    mkdir -p "$stage_dir/usr/bin" \
        "$stage_dir/usr/share/applications" \
        "$stage_dir/usr/share/icons/hicolor/scalable/apps" \
        "$stage_dir/usr/share/metainfo"

    sed "s|^Exec=${exec_name}|Exec=${install_dir}/bin/${exec_name}|" \
        "$env_dir/share/applications/${app_id}.desktop" \
        > "$stage_dir/usr/share/applications/${app_id}.desktop"
    cp -a "$env_dir/share/icons/hicolor/scalable/apps/${app_id}.svg" \
        "$stage_dir/usr/share/icons/hicolor/scalable/apps/"
    cp -a "$env_dir/share/metainfo/${app_id}.metainfo.xml" \
        "$stage_dir/usr/share/metainfo/"
    ln -sfn "${install_dir}/bin/${exec_name}" "$stage_dir/usr/bin/${exec_name}"
}

deb_write_standard_postinst() {
    local stage_dir="$1"
    cat > "$stage_dir/DEBIAN/postinst" <<'EOF'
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
    chmod 755 "$stage_dir/DEBIAN/postinst"
}

deb_generate_md5sums() {
    local stage_dir="$1"
    (
        cd "$stage_dir"
        find . -type f ! -path './DEBIAN/*' -printf '%P\0' | sort -z | xargs -0 -r md5sum
    ) > "$stage_dir/DEBIAN/md5sums"
}

deb_build() {
    local stage_dir="$1"
    local out="$2"
    mkdir -p "$(dirname "$out")"
    rm -f "$out"
    dpkg-deb --build --root-owner-group "$stage_dir" "$out" >/dev/null
    echo "==> Built $out"
    ls -lh "$out"
}

# Run the staged application's launcher with a temporary HOME and the
# offscreen Qt platform.  Extra arguments are forwarded to the executable.
smoke_test_offscreen() {
    local app_dir="$1"
    local exec_name="$2"
    shift 2

    local smoke_home
    smoke_home="$(mktemp -d)"
    echo "==> Smoke test"
    if ! env -i HOME="$smoke_home" PATH=/usr/bin:/bin LANG=C.UTF-8 \
        QT_QPA_PLATFORM=offscreen "$app_dir/bin/$exec_name" "$@"; then
        rm -rf "$smoke_home"
        return 1
    fi
    rm -rf "$smoke_home"
}
