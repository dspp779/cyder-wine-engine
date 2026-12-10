#!/usr/bin/env bash
# Usage: run-master.sh <name> <exe> [args...]   (env passes through, e.g. MallocScribble=1)
set -u
B=${WINE_BUILD:?set WINE_BUILD to an upstream Wine build tree}
S=${REPRO_OUT:?set REPRO_OUT to a scratch folder}
name=$1; shift
export WINEPREFIX=$S/prefix-$name
export WINESERVER=$B/server/wineserver
export DYLD_FALLBACK_LIBRARY_PATH=${DYLD_LIBS:-}
export WINEDEBUG=${WINEDEBUG:--all}
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d;winedbg.exe=d"
W="arch -x86_64 $B/wine"
marker=$S/.marker-$name; touch $marker
before=$(ps -axo pid=,command= | awk '/[Cc]:\\windows\\/ {print $1}' | sort)
echo "== $name  $(date '+%F %T')"
echo "wine: $($W --version 2>&1)  git: $(git -C ${WINE_SRC:-$B/../wine-upstream} rev-parse --short HEAD)"
echo "wineserver: $WINESERVER"
echo "prefix: $WINEPREFIX"
if [ ! -d "$WINEPREFIX" ]; then $W wineboot -i >/dev/null 2>&1; $WINESERVER -w; fi
[ -n "${PERSIST:-}" ] && { $WINESERVER -p; sleep 1; srv0=$(ps -axo pid=,command= | awk -v w="$WINESERVER" '$2==w {print $1; exit}'); echo "persistent wineserver pid $srv0"; }
$W "$@" & wpid=$!
( sleep ${RUN_TIMEOUT:-30}; kill $wpid 2>/dev/null && echo "TIMEOUT: killed after ${RUN_TIMEOUT:-30}s"; sleep 3; kill -9 $wpid 2>/dev/null ) & dog=$!
wait $wpid; echo "exit: $?"; kill $dog 2>/dev/null
sleep 2
if [ -n "${srv0:-}" ]; then kill -0 $srv0 2>/dev/null && echo "persistent wineserver $srv0: alive" || echo "persistent wineserver $srv0: GONE"; fi
if pgrep -f "^$WINESERVER" >/dev/null || ps -axo command | grep -q "^$WINESERVER"; then echo "wineserver: running"; else echo "wineserver: NOT running"; fi
for f in $(find ~/Library/Logs/DiagnosticReports -name 'wineserver*' -newer $marker 2>/dev/null); do echo "crash report: $f"; done
after=$(ps -axo pid=,command= | awk '/[Cc]:\\windows\\/ {print $1}' | sort)
new=$(comm -13 <(echo "$before") <(echo "$after") | tr '\n' ' ')
if [ -n "${new// /}" ]; then
  echo "processes started by this run still alive: $(ps -o pid=,command= -p ${new// /,} | tr '\n' ';')"
  $WINESERVER -k 2>/dev/null; sleep 1; kill $new 2>/dev/null; echo "stopped them"
fi
