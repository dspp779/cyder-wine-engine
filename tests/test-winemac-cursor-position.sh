#!/usr/bin/env bash
# GetCursorPos() must not wait for the macOS main thread (patches/cyder-winemac-cursor-position-off-main-thread.patch).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/cyder-cursor-position.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
PATCH="$ROOT/patches/cyder-winemac-cursor-position-off-main-thread.patch"
mkdir -p "$TMP/dlls/winemac.drv"
cp "$ROOT/tests/fixtures/winemac-cursor-position/cocoa_app.m" "$TMP/dlls/winemac.drv/cocoa_app.m"
cp "$TMP/dlls/winemac.drv/cocoa_app.m" "$TMP/before.m"
python3 - "$ROOT" "$TMP" <<'PY'
from pathlib import Path
import sys
root, tmp = map(Path, sys.argv[1:])
script = (root / 'scripts/build-wine.sh').read_text()
a = script.index('apply_cyder_patch() {')
(tmp / 'apply.sh').write_text(script[a:script.index('\nremove_obsolete_cyder_patch()', a)])
PY
# The production helper, twice: the second run must change nothing.
export WINE_SRC="$TMP" OGOM="$ROOT" DRY_RUN=0
source "$TMP/apply.sh"
apply_cyder_patch "$PATCH"
cp "$TMP/dlls/winemac.drv/cocoa_app.m" "$TMP/after.m"
apply_cyder_patch "$PATCH"
cmp "$TMP/after.m" "$TMP/dlls/winemac.drv/cocoa_app.m"

cat > "$TMP/probe.m" <<'M'
#import <AppKit/AppKit.h>
#include <stdlib.h>
static int used_main;
static CGPoint cgpoint_win_from_mac(CGPoint p) { return p; }
static void OnMainThread(dispatch_block_t block)
{
    used_main++;
    if ([NSThread isMainThread]) block(); else dispatch_sync(dispatch_get_main_queue(), block);
}
@interface WineApplicationController : NSObject
+ (instancetype) sharedController;
- (NSPoint) flippedMouseLocation:(NSPoint)point;
@end
@implementation WineApplicationController
+ (instancetype) sharedController { static id c; if (!c) c = [self new]; return c; }
- (NSPoint) flippedMouseLocation:(NSPoint)point
{ point.y = NSMaxY([[NSScreen screens][0] frame]) - point.y; return point; }
@end
#include SOURCE
int main(int argc, char **argv)
{ @autoreleasepool {
    int expect_main = atoi(argv[1]), i;
    __block int worker_main = 0, ok = 0; __block CGPoint a = {0};
    CGPoint b = {0};
    /* The pointer may move between the two reads, so allow a few tries. */
    for (i = 0; i < 50; i++)
    {
        __block BOOL done = NO;
        used_main = 0;
        dispatch_async(dispatch_get_global_queue(0, 0), ^{
            ok = macdrv_get_cursor_position(&a); worker_main = used_main;
            dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
        });
        while (!done) [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.002]];
        if (!ok || worker_main != expect_main) { fprintf(stderr, "worker: ok=%d main=%d\n", ok, worker_main); return 1; }
        if (![[NSScreen screens] count]) { puts("no display: positions not compared"); return 0; }
        used_main = 0;
        if (!macdrv_get_cursor_position(&b) || used_main != 1) { fprintf(stderr, "main thread path changed\n"); return 1; }
        if (floor(a.x) == floor(b.x) && floor(a.y) == floor(b.y)) return 0;
    }
    fprintf(stderr, "positions differ: %g,%g and %g,%g\n", a.x, a.y, b.x, b.y);
    return 1;
} }
M
for which in before after; do
  clang -fno-objc-arc -Wall -DSOURCE="\"$TMP/$which.m\"" -framework AppKit -o "$TMP/$which" "$TMP/probe.m"
done
"$TMP/before" 1   # control: the original waits for the main thread
"$TMP/after" 0
echo "PASS: cursor position is read without the main thread"
