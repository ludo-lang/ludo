#!/bin/sh
# The project-pinned SDL3 (#150): one upstream release, checked against a
# committed SHA-256 before anything in it is unpacked, built with SDL's own
# CMake into a git-ignored prefix. `make sdl3` and CI both come through here, so
# a development host and CI link the same library.
#
#   tools/build-sdl3.sh PREFIX       build into PREFIX; no-op if it is up to date
#   tools/build-sdl3.sh --packages   print the Debian/Ubuntu packages it needs
#
# This file is the whole pin: the release, the checksum, the flags. The stamp in
# PREFIX is this file's hash and so is CI's cache key, so any edit rebuilds.
#
# To upgrade, change VERSION and SHA256 together, in a commit of their own.
# Take the digest from the release page's asset list, not from this script's
# own mismatch message.
set -eu

VERSION=3.4.22
SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
URL=https://github.com/libsdl-org/SDL/releases/download/release-$VERSION/SDL3-$VERSION.tar.gz

# The compiler, CMake and curl, then the headers of each backend asked for
# below. SDL loads these libraries at run time, so none is a link dependency.
PACKAGES="build-essential cmake curl pkg-config
libx11-dev libxext-dev libxcursor-dev libxfixes-dev libxi-dev libxrandr-dev libxss-dev
libasound2-dev libpulse-dev"

# SDL's CMake turns a backend on when it finds the headers, so left alone the
# result depends on what the host happens to have installed. Everything it would
# probe for is therefore said out loud: on is required, and the rest is off.
# OpenGL is off because the desktop renderer is SDL_GPU (ADR-0057 §3), which on
# Linux is Vulkan, whose headers SDL vendors. Wayland desktops go through XWayland.
FLAGS="
-DCMAKE_BUILD_TYPE=Release
-DCMAKE_INSTALL_LIBDIR=lib
-DSDL_SHARED=OFF -DSDL_STATIC=ON
-DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_DOCS=OFF
-DSDL_X11=ON -DSDL_X11_XTEST=OFF
-DSDL_VULKAN=ON -DSDL_GPU=ON
-DSDL_ALSA=ON -DSDL_PULSEAUDIO=ON
-DSDL_WAYLAND=OFF -DSDL_KMSDRM=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF
-DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_OSS=OFF
-DSDL_DBUS=OFF -DSDL_IBUS=OFF -DSDL_FRIBIDI=OFF -DSDL_LIBTHAI=OFF
-DSDL_LIBUDEV=OFF -DSDL_LIBURING=OFF -DSDL_HIDAPI_LIBUSB=OFF -DSDL_CAMERA=OFF
"
# Read back from SDL's generated config, because a missing audio header is only
# a warning to its CMake.
REQUIRED="SDL_VIDEO_DRIVER_X11 SDL_VIDEO_VULKAN SDL_GPU_VULKAN SDL_AUDIO_DRIVER_ALSA
SDL_AUDIO_DRIVER_PULSEAUDIO"

die() {
    echo "build-sdl3: $*" >&2
    exit 1
}

[ $# -eq 1 ] || die "usage: tools/build-sdl3.sh PREFIX | --packages"
if [ "$1" = --packages ]; then
    echo $PACKAGES
    exit 0
fi

[ "$(uname -s)" = Linux ] || die "Linux is the only platform host so far (#150)"

prefix=$1
stamp=$prefix/ludo-sdl3.stamp
want=$(sha256sum <"$0" | cut -d' ' -f1)
if [ -f "$prefix/lib/libSDL3.a" ] && [ "$(cat "$stamp" 2>/dev/null)" = "$want" ]; then
    touch "$stamp" # so make, which compares times, also sees it as up to date
    echo "SDL $VERSION: $prefix is up to date"
    exit 0
fi

if [ -e "$prefix" ] && [ ! -f "$stamp" ]; then
    die "$prefix exists and is not an SDL this script built; not replacing it"
fi

for tool in curl cmake pkg-config cc; do
    command -v "$tool" >/dev/null || die "$tool not found; on Debian/Ubuntu:
  sudo apt-get install -y $(echo $PACKAGES)"
done

# SDL is built by the host's cc whatever CC this repository is being built with,
# and make's own flags are not SDL's.
unset CC CXX CFLAGS CXXFLAGS CPPFLAGS LDFLAGS MAKEFLAGS MFLAGS MAKELEVEL

mkdir -p "$(dirname "$prefix")"
prefix=$(cd "$(dirname "$prefix")" && pwd)/$(basename "$prefix")
# Beside the prefix, so nothing half-built is ever at it.
work=$(mktemp -d "$prefix.work.XXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

echo "SDL $VERSION: downloading $URL"
curl --proto '=https' --proto-redir '=https' --retry 3 -fsSL -o "$work/sdl3.tar.gz" "$URL" ||
    die "download failed"
got=$(sha256sum <"$work/sdl3.tar.gz" | cut -d' ' -f1)
[ "$got" = "$SHA256" ] || die "CHECKSUM MISMATCH for $URL
  pinned $SHA256
  got    $got
Nothing was unpacked."

mkdir "$work/src"
tar -xzf "$work/sdl3.tar.gz" -C "$work/src" --strip-components=1

echo "SDL $VERSION: configuring"
# shellcheck disable=SC2086 # FLAGS is a list
cmake -G "Unix Makefiles" -S "$work/src" -B "$work/build" -DCMAKE_INSTALL_PREFIX="$prefix" \
    $FLAGS >"$work/configure.log" 2>&1 || {
    cat "$work/configure.log" >&2
    die "configure failed; on Debian/Ubuntu it needs:
  sudo apt-get install -y $(echo $PACKAGES)"
}
config=$(find "$work/build" -name SDL_build_config.h)
for macro in $REQUIRED; do
    grep -q "^#define $macro 1" "$config" || die "$macro is off: its headers are missing; on Debian/Ubuntu:
  sudo apt-get install -y $(echo $PACKAGES)"
done

echo "SDL $VERSION: building"
cmake --build "$work/build" -j "${SDL3_JOBS:-$(nproc)}" >"$work/build.log" 2>&1 || {
    tail -n 50 "$work/build.log" >&2
    die "build failed"
}
cmake --install "$work/build" --prefix "$work/out" >/dev/null
echo "$want" >"$work/out/ludo-sdl3.stamp"
rm -rf "$prefix"
mv "$work/out" "$prefix"
echo "SDL $VERSION: installed in $prefix"
