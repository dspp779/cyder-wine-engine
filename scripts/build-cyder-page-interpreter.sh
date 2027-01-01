#!/usr/bin/env bash
# Build cyder-pageinterp.so: runtime/page-interpreter plus the x86-64 core of
# Blink (github.com/jart/blink, ISC), pinned by commit and patched.
# ntdll.so loads it only in Mabinogi's client; see docs/rosetta-page-interpreter/.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
source "$SCRIPT_DIR/env-x86_64.sh"

BLINK_COMMIT=5d4016be77e8b9284dbf0e73e46b07d3a0484624
# To build without a network, keep a copy once:
#   git init -q --bare tools/archives/blink.git
#   git -C tools/archives/blink.git fetch --depth 1 https://github.com/jart/blink.git <BLINK_COMMIT>:refs/heads/cyder
BLINK_COPY="${OGOM_ARCHIVES_DIR:-$ROOT/tools/archives}/blink.git"
BLINK_URL="${CYDER_BLINK_URL:-}"
if [[ -z "$BLINK_URL" ]]; then
  BLINK_URL=https://github.com/jart/blink.git
  if git -C "$BLINK_COPY" cat-file -e "$BLINK_COMMIT^{commit}" 2>/dev/null; then BLINK_URL="$BLINK_COPY"; fi
fi
SOURCE="$ROOT/runtime/page-interpreter"
WORK="${CYDER_PAGE_INTERP_BUILD_DIR:-$ROOT/build/page-interpreter}"
WINE_INSTALL="${WINE_INSTALL:-$ROOT/install/wine-cx26-x86_64}"
OUTPUT="${CYDER_PAGE_INTERP_OUTPUT:-$WINE_INSTALL/lib/wine/x86_64-unix/cyder-pageinterp.so}"
LICENSE_DIR="${CYDER_PAGE_INTERP_LICENSE_DIR:-$WINE_INSTALL/share/licenses/blink}"
TARGET="${MACOSX_DEPLOYMENT_TARGET:-10.15}"

# Only the processor core: no JIT, system calls, ELF loader or disassembler.
BLINK_FILES="address alu alu1 alu2 alui bcd bit bitscan bmi1 bmi2 breg bus clmul cmpxchg
  cpuid crc32 cvt divmul dll dubble flag flags fpu instruction machine mmx modrm mxcsr
  op101 random rdrand reset sse sse2 sse41 sse42 ssefloat ssemov stack stats string throw
  time uop vigna x86 x86error x87 x87math xadd xchg xmmtype"

BLINK="$WORK/blink"
STAMP="$BLINK_COMMIT $(shasum -a 256 "$SOURCE/blink-fixes.patch" | awk '{print $1}')"
if [[ "$(cat "$WORK/blink.stamp" 2>/dev/null || true)" != "$STAMP" ]]; then
  rm -rf "$BLINK" "$WORK/blink.stamp"
  mkdir -p "$BLINK"
  git -C "$BLINK" init -q
  # The commit id is the checksum of everything fetched.
  git -C "$BLINK" fetch -q --depth 1 "$BLINK_URL" "$BLINK_COMMIT"
  git -C "$BLINK" -c advice.detachedHead=false checkout -q "$BLINK_COMMIT"
  patch --batch -s -p1 -d "$BLINK" <"$SOURCE/blink-fixes.patch"
  printf '%s\n' "$STAMP" >"$WORK/blink.stamp"
fi
cp "$SOURCE/blink-config.h" "$BLINK/config.h"

OBJECTS="$WORK/obj"
rm -rf "$OBJECTS"
mkdir -p "$OBJECTS" "$(dirname "$OUTPUT")" "$LICENSE_DIR"
CC="${CYDER_HOST_CLANG:-/usr/bin/clang}"
FLAGS=(-arch x86_64 -O2 -fPIC -fvisibility=hidden -fno-stack-protector
  -mmacosx-version-min="$TARGET" -I"$BLINK" -I"$SOURCE"
  # no build folder names in the released file
  -ffile-prefix-map="$WORK/"= -ffile-prefix-map="$ROOT/"=)

# shellcheck disable=SC2086
printf '%s\n' $BLINK_FILES |
  xargs -P "$(sysctl -n hw.ncpu)" -I{} "$CC" "${FLAGS[@]}" -w -c "$BLINK/blink/{}.c" -o "$OBJECTS/{}.o"
"$CC" "${FLAGS[@]}" -Wall -c "$SOURCE/page_interp.c" -o "$OBJECTS/cyder_page_interp.o"
"$CC" "${FLAGS[@]}" -Wall -c "$SOURCE/blink_host.c" -o "$OBJECTS/cyder_blink_host.o"
rm -f "$OUTPUT"
"$CC" -arch x86_64 -dynamiclib -mmacosx-version-min="$TARGET" \
  -Wl,-dead_strip -Wl,-install_name,@loader_path/cyder-pageinterp.so \
  -Wl,-exported_symbol,_cyder_page_interp_start \
  -o "$OUTPUT" "$OBJECTS"/*.o
cp "$BLINK/LICENSE" "$LICENSE_DIR/LICENSE"
cp "$SOURCE/THIRD-PARTY.txt" "$LICENSE_DIR/THIRD-PARTY.txt"

echo "Built Cyder page interpreter: $OUTPUT"
otool -l "$OUTPUT" | awk '/minos/{print "  " $0; exit}'
