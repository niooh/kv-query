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
EXTRA_CFLAGS=${EXTRA_CFLAGS:-}
OUTPUT=${OUTPUT:-"$DIST/kv_query$EXE"}
mkdir -p "$DIST"
mkdir -p "$(dirname -- "$OUTPUT")"

# quickjs-ng uses GNU/POSIX extensions on Unix (syscall, tm_gmtoff, etc.).
# Keep this flag off MinGW, where the Windows API is used instead.
if [ -z "$EXE" ]; then
  PLATFORM_CFLAGS="-D_GNU_SOURCE"
else
  PLATFORM_CFLAGS=""
fi

# The Apple linker does not accept the GNU-style -s driver flag reliably.
STRIP_FLAG="-s"
if [ "$(uname -s)" = "Darwin" ]; then
  STRIP_FLAG=""
fi

# Use package.json's version when Node is available; otherwise the C source
# falls back to 0.0.0 so a build without version injection is distinguishable.
VERSION_FLAG=""
if command -v node >/dev/null 2>&1; then
  CLI_VERSION=$(node "$ROOT/scripts/version.js" 2>/dev/null || true)
  if [ -n "$CLI_VERSION" ]; then
    VERSION_FLAG="-DKV_QUERY_VERSION=\"$CLI_VERSION\""
  fi
fi

"$CC" $PLATFORM_CFLAGS $EXTRA_CFLAGS $VERSION_FLAG -Os $STRIP_FLAG -o "$OUTPUT" \
  "$SRC/kv_query.c" "$SRC/js_config.c" \
  "$VENDOR/quickjs.c" "$VENDOR/libregexp.c" "$VENDOR/libunicode.c" "$VENDOR/dtoa.c" \
  -I"$SRC" -I"$VENDOR" -lm

# Seed the portable runtime config on first build; keep local edits afterwards.
if [ ! -f "$DIST/config.js" ]; then
  cp "$SRC/data/config.js" "$DIST/config.js"
fi

echo "Built: $OUTPUT"
