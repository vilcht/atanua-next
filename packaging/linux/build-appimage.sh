#!/usr/bin/env bash
# Builds Atanua-Next-x86_64.AppImage.
#
#   packaging/linux/build-appimage.sh            # builds inside an Ubuntu 22.04 container
#   NO_CONTAINER=1 packaging/linux/build-appimage.sh   # builds on this machine
#
# The container build (podman or docker) links against glibc 2.35, so the AppImage
# runs on Ubuntu 22.04 / Debian 12 / Fedora 36 and anything newer. SDL2 is built from
# source (same version as the Windows build) and bundled; X11/Wayland/audio backends
# are loaded from the host at runtime by SDL.
set -euo pipefail

SDL2_VERSION=${SDL2_VERSION:-2.32.10}
IMAGE=${IMAGE:-docker.io/library/ubuntu:22.04}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)

if [[ -z "${NO_CONTAINER:-}" && -z "${IN_CONTAINER:-}" ]]; then
    ENGINE=${ENGINE:-$(command -v podman || command -v docker || true)}
    if [[ -z "$ENGINE" ]]; then
        echo "podman/docker not found; run with NO_CONTAINER=1 to build on the host" >&2
        exit 1
    fi
    OWNER_ARGS=()
    # rootless podman maps container root to the calling user; docker needs a chown
    [[ "$(basename "$ENGINE")" == docker ]] && OWNER_ARGS=(-e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)")
    exec "$ENGINE" run --rm -e IN_CONTAINER=1 -e SDL2_VERSION="$SDL2_VERSION" "${OWNER_ARGS[@]}" \
        -v "$ROOT:/src:Z" -w /src "$IMAGE" \
        bash packaging/linux/build-appimage.sh
fi

BUILD="$ROOT/out_linux"
mkdir -p "$BUILD"

if [[ -n "${IN_CONTAINER:-}" ]]; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends \
        build-essential cmake ninja-build pkg-config wget ca-certificates file \
        libgl-dev libglu1-mesa-dev libegl-dev libgles-dev \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev \
        libxss-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev \
        libdrm-dev libgbm-dev libasound2-dev libpulse-dev libpipewire-0.3-dev \
        libdbus-1-dev libibus-1.0-dev libudev-dev >/dev/null
fi

# --- SDL2 from source --------------------------------------------------------
SDL_PREFIX="$BUILD/sdl2-$SDL2_VERSION"
if [[ ! -x "$SDL_PREFIX/bin/sdl2-config" ]]; then
    cd "$BUILD"
    wget -q -O "SDL2-$SDL2_VERSION.tar.gz" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-$SDL2_VERSION.tar.gz"
    rm -rf "SDL2-$SDL2_VERSION" && tar xzf "SDL2-$SDL2_VERSION.tar.gz"
    cmake -S "SDL2-$SDL2_VERSION" -B sdl-build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SDL_PREFIX" \
        -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_RPATH=OFF
    cmake --build sdl-build
    cmake --install sdl-build
fi

# --- Atanua --------------------------------------------------------------------
cd "$ROOT"
make -j"$(nproc)" OUTDIR=out_linux/obj SDL2_CONFIG="$SDL_PREFIX/bin/sdl2-config"

# --- AppDir ----------------------------------------------------------------------
APPDIR="$BUILD/AppDir"
rm -rf "$APPDIR"
install -Dm755 atanua "$APPDIR/usr/bin/atanua"
mkdir -p "$APPDIR/usr/share/atanua-next"
cp -r data "$APPDIR/usr/share/atanua-next/"
install -Dm644 LICENSE "$APPDIR/usr/share/doc/atanua-next/LICENSE"
install -Dm644 readme.md "$APPDIR/usr/share/doc/atanua-next/readme.md"
install -Dm644 LLMS.md "$APPDIR/usr/share/doc/atanua-next/LLMS.md"
install -Dm644 packaging/chips.json "$APPDIR/usr/share/doc/atanua-next/chips.json"

TOOLS="$BUILD/tools"
mkdir -p "$TOOLS"
LINUXDEPLOY="$TOOLS/linuxdeploy-x86_64.AppImage"
if [[ ! -x "$LINUXDEPLOY" ]]; then
    wget -q -O "$LINUXDEPLOY" \
        https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
    chmod +x "$LINUXDEPLOY"
fi

export APPIMAGE_EXTRACT_AND_RUN=1   # no FUSE needed (containers, CI)
export LD_LIBRARY_PATH="$SDL_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export LDAI_OUTPUT="$ROOT/Atanua-Next-x86_64.AppImage"
"$LINUXDEPLOY" --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/atanua" \
    --desktop-file packaging/linux/atanua-next.desktop \
    --icon-file packaging/linux/atanua-next.png \
    --output appimage

if [[ -n "${HOST_UID:-}" ]]; then
    chown -R "$HOST_UID:$HOST_GID" "$BUILD" atanua "$LDAI_OUTPUT" 2>/dev/null || true
fi
echo "Built $LDAI_OUTPUT"
