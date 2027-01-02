#!/usr/bin/env bash
# cyder-ntdll-page-interpreter.patch and cyder-pageinterp.so: wiring, apply
# order and round-trip on the CX26 sources, then the library itself: lengths of
# instructions, random instructions and jumps against Rosetta, code that changes, and
# how the block is taken and given back.
# The programs that need Wine are listed in docs/rosetta-page-interpreter/README.md.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ARCHIVE="${CX26_SOURCE_ARCHIVE:-$ROOT/tools/archives/crossover-sources-26.3.0.tar.gz}"
PATCH="$ROOT/patches/cyder-ntdll-page-interpreter.patch"
HEADER="$ROOT/runtime/page-interpreter/page_interp.h"
FIXTURES="$ROOT/tests/fixtures/page-interpreter"

fail() { echo "FAIL $*" >&2; exit 1; }

grep -Fq 'apply_cyder_patch "$OGOM/patches/cyder-ntdll-page-interpreter.patch"' "$ROOT/scripts/build-wine.sh" || fail "build-wine.sh does not apply the patch"
grep -Fq 'build-cyder-page-interpreter.sh' "$ROOT/scripts/build-wine.sh" || fail "build-wine.sh does not build the library"
grep -Fq 'Missing cyder-pageinterp.so' "$ROOT/scripts/pack-engine-artifact.sh" || fail "packing does not require the library"
grep -Fq 'cyder-ntdll-page-interpreter.patch' "$ROOT/patches/README.md" || fail "patches/README.md entry missing"
grep -Fq '"cyder-ntdll-page-interpreter.patch"' "$ROOT/config/engine-release.json" || fail "engine-release.json patch entry missing"
grep -Fq '"page-interpreter-v1"' "$ROOT/config/engine-release.json" || fail "engine-release.json capability missing"

# Both sides of the interface must describe the same structures.
interface() {
  sed -E 's/^\+//' "$1" | awk '/^#define CYDER_PAGE_INTERP_VERSION/ {print} /^struct cyder_page_interp_(host|ops)$/ {on=1} on {print} on && /^};/ {on=0}'
}
[[ -n "$(interface "$HEADER")" ]] || fail "no interface found in page_interp.h"
diff <(interface "$HEADER") <(interface "$PATCH") || fail "page_interp.h and the patch declare different interfaces"

# Off unless it is Mabinogi's client, or a program named by the variable, under Rosetta.
for text in 'CYDER_PAGE_INTERP" )' 'is_mabinogi_client( path )' 'sysctl.proc_translated' 'RTLD_LOCAL | RTLD_NOW' \
    'cyder_page_interp->unmapped( start, size )' 'return cyder_page_interp->protect( base, size, unix_prot )'; do
  grep -Fq "$text" "$PATCH" || fail "patch lacks: $text"
done

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/cyder-page-interp.XXXXXX")"
trap 'rm -rf "$TMP_DIR"' EXIT

if [[ -f "$ARCHIVE" ]]; then
  SOURCE="$TMP_DIR/sources/wine"
  FILES=(loader.c signal_x86_64.c unix_private.h virtual.c)
  tar -xzf "$ARCHIVE" -C "$TMP_DIR" "${FILES[@]/#/sources/wine/dlls/ntdll/unix/}"
  before="$(cd "$SOURCE" && find . -type f | sort | xargs shasum -a 256)"
  patch --forward --batch -s -p1 -d "$SOURCE" <"$PATCH" || fail "patch does not apply"
  grep -Fq 'init_cyder_page_interp();' "$SOURCE/dlls/ntdll/unix/loader.c" || fail "marker missing"
  patch --reverse --batch -s -p1 -d "$SOURCE" <"$PATCH"
  find "$SOURCE" -name '*.orig' -delete
  [[ "$before" == "$(cd "$SOURCE" && find . -type f | sort | xargs shasum -a 256)" ]] || fail "round-trip changed the sources"
else
  echo "SKIP patch round-trip: source archive not found at $ARCHIVE"
fi

# The library: use a built one, or build it.
LIBRARY="${CYDER_PAGE_INTERP_LIBRARY:-}"
if [[ -z "$LIBRARY" ]]; then
  LIBRARY="$TMP_DIR/cyder-pageinterp.so"
  CYDER_PAGE_INTERP_OUTPUT="$LIBRARY" bash "$ROOT/scripts/build-cyder-page-interpreter.sh" >"$TMP_DIR/build.log" 2>&1 ||
    { cat "$TMP_DIR/build.log" >&2; fail "the library does not build"; }
fi
[[ "$(lipo -archs "$LIBRARY")" == x86_64 ]] || fail "the library is not x86_64"
otool -l "$LIBRARY" | grep -Eq 'minos 10\.15$|version 10\.15$' || fail "the library does not target macOS 10.15"
[[ "$(nm -gU "$LIBRARY" | awk '{print $3}')" == _cyder_page_interp_start ]] || fail "unexpected exports"

if strings "$LIBRARY" | grep -Eq "^/(Users|private|var)/"; then fail "the library contains build folder names"; fi

if ! arch -x86_64 /usr/bin/true 2>/dev/null || [[ "$(arch -x86_64 /usr/sbin/sysctl -n sysctl.proc_translated 2>/dev/null)" != 1 ]]; then
  echo "PASS page interpreter wiring and library; SKIP running it: no Rosetta"
  exit 0
fi
for name in lengths changes fuzz flow edges takeover; do
  /usr/bin/clang -arch x86_64 -O2 -w -I"$ROOT/runtime/page-interpreter" "$FIXTURES/$name.c" -o "$TMP_DIR/$name"
done
"$TMP_DIR/lengths" || fail "lengths of instructions"
"$TMP_DIR/changes" "$LIBRARY" || fail "code that changes, or at the end of the page"
"$TMP_DIR/edges" "$LIBRARY" || fail "edges of the page"
pids=()
for seed in 1 2 3; do
  "$TMP_DIR/fuzz" "$LIBRARY" 10000 "$seed" >"$TMP_DIR/run-fuzz-$seed.log" & pids+=("$!")
  # more programs than one area has room for, so that it is emptied as well
  "$TMP_DIR/flow" "$LIBRARY" "$seed" 200 >"$TMP_DIR/run-flow-$seed.log" & pids+=("$!")
  "$TMP_DIR/flow" "$LIBRARY" "$((seed + 10))" 100 signals >"$TMP_DIR/run-flow-signals-$seed.log" & pids+=("$!")
done
for how in fixed shared quiet freed part killed none; do
  "$TMP_DIR/takeover" "$LIBRARY" "$how" >"$TMP_DIR/run-takeover-$how.log" 2>&1 & pids+=("$!")
done
status=0
for pid in "${pids[@]}"; do wait "$pid" || status=1; done
tail -n 99 "$TMP_DIR"/run-*.log
[[ "$status" == 0 ]] || fail "copies and Rosetta disagree, or the block was not taken and given back properly"

echo "PASS page interpreter: wiring, round-trip, library, lengths, changing code, edges, taking the block, random instructions and random jumps"
