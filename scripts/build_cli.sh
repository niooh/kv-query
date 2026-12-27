#!/bin/sh
# Build the portable kv_query CLI with an embedded QuickJS engine (quickjs-ng).
# Requires a C compiler (GCC/Clang). Output: dist/kv_query(.exe) beside config.js.
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
SRC="$ROOT/src/terminal"
VENDOR="$SRC/vendor/quickjs"
DIST="$ROOT/dist"

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;;
  *) EXE="" ;;
esac

CC=${CC:-gcc}
mkdir -p "$DIST"

# quickjs-ng uses GNU/POSIX extensions on Unix.
# Keep this flag off MinGW, where the Windows API is used instead.
if [ -z "$EXE" ]; then
  PLATFORM_CFLAGS="-D_GNU_SOURCE"
else
  PLATFORM_CFLAGS=""
fi

"$CC" $PLATFORM_CFLAGS -Os -s -o "$DIST/kv_query$EXE" \
  "$SRC/kv_query.c" "$SRC/js_config.c" \
  "$VENDOR/quickjs.c" "$VENDOR/libregexp.c" "$VENDOR/libunicode.c" "$VENDOR/dtoa.c" \
  -I"$SRC" -I"$VENDOR" -lm

# Seed the portable runtime config on first build.
if [ ! -f "$DIST/config.js" ]; then
  cp "$SRC/data/config.js" "$DIST/config.js"
fi

echo "Built: $DIST/kv_query$EXE"
