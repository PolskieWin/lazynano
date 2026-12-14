#!/usr/bin/env bash
set -euo pipefail

# Default install prefix: $PREFIX on Termux (/data/data/com.termux/files/usr),
# or /usr/local on standard Linux, so `lazynano` is globally on PATH from any directory.
PREFIX_DIR="${PREFIX_DIR:-${PREFIX:-/usr/local}}"
SYSCONF_DIR="${SYSCONF_DIR:-${PREFIX:-/etc}}"
if [ "$SYSCONF_DIR" != "/etc" ] && [ -d "$SYSCONF_DIR/etc" ]; then
    SYSCONF_DIR="$SYSCONF_DIR/etc"
fi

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
    mkdir -p "$PREFIX_DIR/bin"
    install -m 755 src/lazynano "$PREFIX_DIR/bin/lazynano"
    echo "Installed: $PREFIX_DIR/bin/lazynano"
fi
