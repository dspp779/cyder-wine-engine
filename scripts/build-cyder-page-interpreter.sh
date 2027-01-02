#!/usr/bin/env bash
# Build cyder-pageinterp.so from runtime/page-interpreter.
# ntdll.so loads it only in Mabinogi's client; see docs/rosetta-page-interpreter/.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
source "$SCRIPT_DIR/env-x86_64.sh"

SOURCE="$ROOT/runtime/page-interpreter"
WINE_INSTALL="${WINE_INSTALL:-$ROOT/install/wine-cx26-x86_64}"
OUTPUT="${CYDER_PAGE_INTERP_OUTPUT:-$WINE_INSTALL/lib/wine/x86_64-unix/cyder-pageinterp.so}"
TARGET="${MACOSX_DEPLOYMENT_TARGET:-10.15}"
CC="${CYDER_HOST_CLANG:-/usr/bin/clang}"

mkdir -p "$(dirname "$OUTPUT")"
rm -f "$OUTPUT"
# -ffile-prefix-map: no build folder names in the released file
"$CC" -arch x86_64 -dynamiclib -O2 -fvisibility=hidden -fno-stack-protector -Wall \
  -mmacosx-version-min="$TARGET" -I"$SOURCE" -ffile-prefix-map="$ROOT/"= \
  -Wl,-dead_strip -Wl,-install_name,@loader_path/cyder-pageinterp.so \
  -Wl,-exported_symbol,_cyder_page_interp_start \
  -o "$OUTPUT" "$SOURCE/page_interp.c"

echo "Built Cyder page library: $OUTPUT"
otool -l "$OUTPUT" | awk '/minos/{print "  " $0; exit}'
