#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tests/assert.sh"

PATCH_FILE="$ROOT/patches/maplestory-cx26-file-cache-adaptive.patch"
CAPACITY_PATCH_FILE="$ROOT/patches/maplestory-cx26-file-cache-capacity.patch"
FAST_HIT_PATCH_FILE="$ROOT/patches/maplestory-cx26-file-cache-fast-hit.patch"
HIT_PREWARM_PATCH_FILE="$ROOT/patches/maplestory-cx26-file-cache-hit-prewarm.patch"
READAHEAD_PATCH_FILE="$ROOT/patches/maplestory-cx26-wz-readahead.patch"
BUILD_SCRIPT="$(<"$ROOT/scripts/build-wine.sh")"

[[ -f "$PATCH_FILE" ]] || {
  echo "ASSERT failed: missing adaptive MapleStory file-cache patch" >&2
  exit 1
}
assert_contains "$BUILD_SCRIPT" "maplestory-cx26-file-cache-adaptive.patch" \
  "MapleStory builds should apply the adaptive file-cache patch"
assert_contains "$(<"$PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_MIN_WINDOW" \
  "adaptive patch should contain its idempotence marker"
[[ -f "$CAPACITY_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing production cache-capacity patch" >&2
  exit 1
}
assert_contains "$BUILD_SCRIPT" "maplestory-cx26-file-cache-capacity.patch" \
  "MapleStory builds should apply the production cache-capacity patch"
assert_contains "$(<"$CAPACITY_PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_SLOTS 512" \
  "production cache-capacity patch should select 512 slots"
[[ -f "$READAHEAD_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing WZ read-ahead patch" >&2
  exit 1
}
assert_contains "$BUILD_SCRIPT" 'apply_maplestory_patch "maplestory-cx26-wz-readahead.patch"' \
  "MapleStory builds should apply the WZ read-ahead patch"
assert_contains "$BUILD_SCRIPT" '"dlls/ntdll/unix/file.c" "CYDER_MAPLESTORY_READAHEAD_CHUNK"' \
  "WZ read-ahead apply should check its marker"
capacity_line="$(grep -n 'maplestory-cx26-file-cache-capacity.patch' "$ROOT/scripts/build-wine.sh" | head -1 | cut -d: -f1)"
readahead_line="$(grep -n 'maplestory-cx26-wz-readahead.patch' "$ROOT/scripts/build-wine.sh" | head -1 | cut -d: -f1)"
[[ "$readahead_line" -gt "$capacity_line" ]] || {
  echo "ASSERT failed: WZ read-ahead must apply after the cache-capacity patch" >&2
  exit 1
}
assert_contains "$(<"$ROOT/config/engine-release.json")" '"maplestory-cx26-wz-readahead.patch"' \
  "engine-release.json should list the WZ read-ahead patch"
assert_contains "$(<"$ROOT/patches/README.md")" '| `maplestory-cx26-wz-readahead.patch` | `CYDER_MAPLESTORY_READAHEAD_CHUNK`' \
  "patches/README.md should record the WZ read-ahead marker"
readahead_patch="$(<"$READAHEAD_PATCH_FILE")"
assert_contains "$readahead_patch" 'getenv( "CYDER_MAPLESTORY_READAHEAD" )' \
  "WZ read-ahead should be gated by CYDER_MAPLESTORY_READAHEAD"
assert_contains "$readahead_patch" 'fcntl( fd, F_RDADVISE, &advice );' \
  "WZ read-ahead should use the asynchronous F_RDADVISE hint"
[[ "$readahead_patch" != *"pthread_create"* ]] || {
  echo "ASSERT failed: WZ read-ahead must not start threads" >&2
  exit 1
}
LAZY_PATCH_FILE="$ROOT/patches/maplestory-cx26-wz-lazy-position.patch"
[[ -f "$LAZY_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing WZ lazy file-position patch" >&2
  exit 1
}
assert_contains "$BUILD_SCRIPT" '"dlls/ntdll/unix/file.c" "cyder_maplestory_lazy_position_enabled"' \
  "WZ lazy position apply should check its marker"
lazy_line="$(grep -n 'maplestory-cx26-wz-lazy-position.patch' "$ROOT/scripts/build-wine.sh" | head -1 | cut -d: -f1)"
[[ "$lazy_line" -gt "$readahead_line" ]] || {
  echo "ASSERT failed: WZ lazy position must apply after the read-ahead patch" >&2
  exit 1
}
assert_contains "$(<"$ROOT/config/engine-release.json")" '"maplestory-cx26-wz-lazy-position.patch"' \
  "engine-release.json should list the WZ lazy position patch"
assert_contains "$(<"$ROOT/patches/README.md")" '| `maplestory-cx26-wz-lazy-position.patch` | `cyder_maplestory_lazy_position_enabled`' \
  "patches/README.md should record the WZ lazy position marker"
lazy_patch="$(<"$LAZY_PATCH_FILE")"
assert_contains "$lazy_patch" 'getenv( "CYDER_MAPLESTORY_LAZY_POSITION" )' \
  "WZ lazy position should be gated by CYDER_MAPLESTORY_LAZY_POSITION"
# Everything that can see the host fd must move it to the real position first.
for lazy_sync in \
  '+                cyder_maplestory_file_position_sync( handle, FALSE );' \
  '+        cyder_maplestory_file_position_sync( handle, TRUE );' \
  '+    if (source_process == NtCurrentProcess()) cyder_maplestory_file_position_sync( source, TRUE );' \
  '+        if (p->Inherit) cyder_maplestory_file_position_sync( handle, TRUE );' \
  '+    entry->position_shared = (attributes & OBJ_INHERIT) != 0;'; do
  assert_contains "$lazy_patch" "$lazy_sync" "WZ lazy position should sync the host fd: $lazy_sync"
done
PREFETCH_PATCH_FILE="$ROOT/patches/maplestory-cx26-wz-prefetch.patch"
[[ -f "$PREFETCH_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing WZ prefetch patch" >&2
  exit 1
}
assert_contains "$BUILD_SCRIPT" '"dlls/ntdll/unix/file.c" "CYDER_MAPLESTORY_PREFETCH_WINDOW"' \
  "WZ prefetch apply should check its marker"
prefetch_line="$(grep -n 'maplestory-cx26-wz-prefetch.patch' "$ROOT/scripts/build-wine.sh" | head -1 | cut -d: -f1)"
[[ "$prefetch_line" -gt "$lazy_line" ]] || {
  echo "ASSERT failed: WZ prefetch must apply after the lazy position patch" >&2
  exit 1
}
assert_contains "$(<"$ROOT/config/engine-release.json")" '"maplestory-cx26-wz-prefetch.patch"' \
  "engine-release.json should list the WZ prefetch patch"
assert_contains "$(<"$ROOT/patches/README.md")" '| `maplestory-cx26-wz-prefetch.patch` | `CYDER_MAPLESTORY_PREFETCH_WINDOW`' \
  "patches/README.md should record the WZ prefetch marker"
prefetch_patch="$(<"$PREFETCH_PATCH_FILE")"
assert_contains "$prefetch_patch" 'getenv( "CYDER_MAPLESTORY_PREFETCH" )' \
  "WZ prefetch should be gated by CYDER_MAPLESTORY_PREFETCH"
assert_contains "$prefetch_patch" "if (list && list[0] != '/') list = NULL;" \
  "WZ prefetch should only accept an absolute list path"
assert_contains "$prefetch_patch" 'pthread_sigmask( SIG_BLOCK, &all, &old );' \
  "the WZ prefetch thread has no TEB, so it must block all signals"
assert_contains "$prefetch_patch" 'st.st_size == size && st.st_mtime == mtime' \
  "WZ prefetch should ignore the windows of changed files"
assert_contains "$prefetch_patch" 'if (locked + end - start > CYDER_MAPLESTORY_PREFETCH_LOCKED) return;' \
  "WZ prefetch must limit the memory it locks"
assert_contains "$prefetch_patch" 'munmap( views[i].base, views[i].size );  /* unlocks */' \
  "WZ prefetch must release what the game has read"
assert_contains "$prefetch_patch" 'rename( tmp, list )' \
  "WZ prefetch should replace its list atomically"
[[ -f "$FAST_HIT_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing MapleStory file-cache fast-hit patch (kept for research)" >&2
  exit 1
}
if [[ "$BUILD_SCRIPT" == *"maplestory-cx26-file-cache-fast-hit.patch"* ]]; then
  echo "ASSERT failed: fast-hit (FAST_HIT) must stay outside the production patch stack" >&2
  exit 1
fi
release_manifest="$(<"$ROOT/config/engine-release.json")"
if [[ "$release_manifest" == *"maplestory-cx26-file-cache-fast-hit.patch"* ]]; then
  echo "ASSERT failed: fast-hit must not be listed in engine-release.json" >&2
  exit 1
fi
assert_contains "$(<"$FAST_HIT_PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_FAST_HIT_MARKER" \
  "fast-hit patch should contain its idempotence marker"
assert_contains "$(<"$FAST_HIT_PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_FAST_HIT" \
  "fast-hit patch should gate TLS／unlocked fill behind FAST_HIT"
assert_contains "$(<"$FAST_HIT_PATCH_FILE")" "CYDER_MAPLESTORY_IO_CACHE_TIMING" \
  "fast-hit patch should include Stage 0 cache timing"
[[ -f "$HIT_PREWARM_PATCH_FILE" ]] || {
  echo "ASSERT failed: missing MapleStory file-cache hit-prewarm patch (kept for research)" >&2
  exit 1
}
if [[ "$BUILD_SCRIPT" == *"maplestory-cx26-file-cache-hit-prewarm.patch"* ]]; then
  echo "ASSERT failed: hit-prewarm (H2) must stay outside the production patch stack" >&2
  exit 1
fi
if [[ "$release_manifest" == *"maplestory-cx26-file-cache-hit-prewarm.patch"* ]]; then
  echo "ASSERT failed: hit-prewarm (H2) must not be listed in engine-release.json" >&2
  exit 1
fi
assert_contains "$(<"$HIT_PREWARM_PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_HIT_PREWARM_MARKER" \
  "hit-prewarm patch should contain its idempotence marker"
assert_contains "$(<"$HIT_PREWARM_PATCH_FILE")" "CYDER_MAPLESTORY_FILE_CACHE_PREWARM_IN_PROCESS" \
  "hit-prewarm should reuse the IN_PROCESS flag"
assert_contains "$(<"$HIT_PREWARM_PATCH_FILE")" "Data/Effect/Effect_000.wz" \
  "hit-prewarm should target the H1 Effect index"
for diagnostic_patch in \
  maplestory-cx26-io-ring.patch \
  maplestory-cx26-io-ring-arm.patch \
  maplestory-cx26-io-summary.patch \
  maplestory-cx26-io-timeline.patch \
  maplestory-cx26-io-cache-stats.patch \
  maplestory-cx26-section-map-summary.patch \
  maplestory-cx26-file-cache-fast-hit.patch \
  maplestory-cx26-file-cache-hit-prewarm.patch \
  maplestory-cx26-file-cache-prewarm.patch \
  maplestory-cx26-file-cache-prewarm-followup.patch \
  maplestory-cx26-file-cache-prewarm-host-path.patch \
  maplestory-cx26-file-cache-prewarm-deferred-start.patch; do
  if [[ "$BUILD_SCRIPT" == *"$diagnostic_patch"* ]]; then
    echo "ASSERT failed: $diagnostic_patch must remain outside the production patch stack" >&2
    exit 1
  fi
done

archive="$ROOT/tools/archives/crossover-sources-26.3.0.tar.gz"
if [[ -f "$archive" ]]; then
  tmp="$(mktemp -d "${TMPDIR:-/tmp}/cyder-maplestory-file-cache.XXXXXX")"
  trap 'rm -rf "$tmp"' EXIT
  tar -xzf "$archive" -C "$tmp"
  for prerequisite in \
    maplestory-cx26-file-cache-adaptive.patch \
    maplestory-cx26-file-cache-capacity.patch \
    maplestory-cx26-wz-readahead.patch \
    maplestory-cx26-wz-lazy-position.patch \
    maplestory-cx26-wz-prefetch.patch; do
    patch --forward --batch -s -p1 -d "$tmp/sources/wine" < "$ROOT/patches/$prerequisite"
  done
  grep -Fq 'CYDER_MAPLESTORY_READAHEAD_CHUNK' "$tmp/sources/wine/dlls/ntdll/unix/file.c" || {
    echo "ASSERT failed: WZ read-ahead marker missing after apply" >&2
    exit 1
  }
  # A closed handle must drop its cache entry: the handle value and the host fd
  # are reused.  A clean tree had the function but no caller until this patch.
  grep -Fq '    cyder_maplestory_file_cache_remove( handle );' "$tmp/sources/wine/dlls/ntdll/unix/server.c" || {
    echo "ASSERT failed: NtClose must remove the handle from the WZ cache" >&2
    exit 1
  }
  grep -Fq 'CYDER_MAPLESTORY_PREFETCH_WINDOW' "$tmp/sources/wine/dlls/ntdll/unix/file.c" || {
    echo "ASSERT failed: WZ prefetch marker missing after apply" >&2
    exit 1
  }
  patch --reverse --batch -s -p1 -d "$tmp/sources/wine" < "$PREFETCH_PATCH_FILE" || {
    echo "ASSERT failed: WZ prefetch does not reverse cleanly" >&2
    exit 1
  }
  patch --reverse --batch --dry-run -s -p1 -d "$tmp/sources/wine" < "$LAZY_PATCH_FILE" || {
    echo "ASSERT failed: WZ lazy position does not reverse cleanly" >&2
    exit 1
  }
  echo "PASS: MapleStory production file-cache patches apply to CX26.3.0"
else
  echo "SKIP: CX26.3.0 source archive is not available"
fi

echo "PASS test-maplestory-file-cache-patch"
