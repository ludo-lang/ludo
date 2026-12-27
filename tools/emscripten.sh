#!/bin/sh
# The project-pinned Emscripten (#227), the compiler of the web build and of nothing else.
#
#   tools/emscripten.sh install PREFIX   install it into PREFIX; no-op if it is there
#   tools/emscripten.sh check            is the emcc on PATH the pinned one?
#
# After installing, `. PREFIX/emsdk_env.sh` puts it on PATH. An Emscripten installed some
# other way will do, if it is this version.
#
# This file is the whole pin. The commit is of emsdk, Emscripten's own installer, whose
# table gives the exact build of every version, so the two change together. CI's cache keys
# have this file's hash in them, and an SDL3 built by another version is built again.
set -eu

VERSION=7.0.5
EMSDK=5ae2b4675db7bf3f066f9b2c74f6e45837e2c0dd
URL=https://github.com/emscripten-core/emsdk

die() {
    echo "emscripten: $*" >&2
    exit 1
}

case "$#:${1-}" in
1:check)
    command -v emcc >/dev/null || die "emcc not found. The web build needs Emscripten $VERSION:
  tools/emscripten.sh install .deps/emsdk
  . .deps/emsdk/emsdk_env.sh"
    got=$(emcc --version | sed -n '1s/.*) \([0-9.]*\) .*/\1/p')
    [ "$got" = "$VERSION" ] || die "the emcc on PATH is $got, and the pinned one is $VERSION"
    ;;
2:install)
    prefix=$2
    stamp=$prefix/ludo-emscripten.stamp
    if [ "$(cat "$stamp" 2>/dev/null)" = "$EMSDK" ]; then
        echo "Emscripten $VERSION: $prefix is up to date"
        exit 0
    fi
    if [ -e "$prefix" ] && [ ! -d "$prefix/.git" ]; then
        die "$prefix exists and is not an emsdk; not touching it"
    fi
    mkdir -p "$prefix"
    git -C "$prefix" init -q
    git -C "$prefix" fetch -q --depth 1 "$URL" "$EMSDK"
    git -C "$prefix" checkout -q --detach FETCH_HEAD
    "$prefix/emsdk" install "$VERSION"
    "$prefix/emsdk" activate "$VERSION"
    rm -rf "$prefix/downloads"
    echo "$EMSDK" >"$stamp"
    ;;
*) die "usage: tools/emscripten.sh install PREFIX | check" ;;
esac
