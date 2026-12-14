#!/usr/bin/env bash
set -euo pipefail

PREFIX_DIR="${PREFIX_DIR:-$HOME/.local}"
SYSCONF_DIR="${SYSCONF_DIR:-${PREFIX:-/usr}/etc}"

if [ ! -f Makefile ]; then
    ./configure \
        --prefix="$PREFIX_DIR" \
        --sysconfdir="$SYSCONF_DIR" \
        --disable-nls \
        --enable-utf8 \
        CFLAGS="-O3 -pipe"
fi

EXTRA_LIBS=""
if [ -n "${PREFIX:-}" ] && [ -f "$PREFIX/lib/libandroid-support.so" ]; then
    EXTRA_LIBS="-landroid-support"
fi

JOBS="$(nproc 2>/dev/null || echo 4)"

make -j"$JOBS" -C lib

BASE_LIBS="$(grep '^LIBS =' src/Makefile | sed 's/^LIBS = //')"
make -j"$JOBS" -C src \
    CFLAGS="-O3 -pipe -Wall" \
    LDFLAGS="-Wl,--as-needed" \
    LIBS="$EXTRA_LIBS $BASE_LIBS"

if command -v strip >/dev/null 2>&1; then
    strip src/lazynano || true
fi

if [ "${1:-}" = "--install" ]; then
    make -C src install
    echo "Installed: $PREFIX_DIR/bin/lazynano and $PREFIX_DIR/bin/lzn"
fi
