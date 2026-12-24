#!/bin/sh
# Does this compiler really give AddressSanitizer? `zig cc` 0.15.1 silently drops
# `address` from -fsanitize=address,undefined, so a green run under it says
# nothing about memory. This builds a use after free with the Makefile's own
# flags and requires ASan to report it.
#
#   tools/check-asan.sh COMPILER...
set -u

work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
cat >"$work/stale.c" <<'C'
#include <stdlib.h>
int main(int argc, char **argv) {
    char *bytes = malloc(4);
    (void)argv;
    free(bytes);
    return bytes[argc];
}
C
if ! "$@" -fsanitize=address,undefined -g -o "$work/stale" "$work/stale.c"; then
    echo "check-asan: '$*' cannot build with -fsanitize=address,undefined" >&2
    exit 1
fi
"$work/stale" >"$work/out" 2>&1
if ! grep -q "AddressSanitizer: heap-use-after-free" "$work/out"; then
    echo "check-asan: '$*' accepts -fsanitize=address,undefined and gives no ASan" >&2
    exit 1
fi
echo "ASan is live under '$*'"
