#!/usr/bin/env bash
B=${WINE_BUILD:?set WINE_BUILD to an upstream Wine build tree}; S=${REPRO_OUT:?set REPRO_OUT to a scratch folder}
export WINEPREFIX=$S/prefix-sigterm WINESERVER=$B/server/wineserver WINEDEBUG=-all
export DYLD_FALLBACK_LIBRARY_PATH=${DYLD_LIBS:-}
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d;winedbg.exe=d"
[ -n "${SCRIBBLE:-}" ] && export MallocScribble=1
sys() { ps -axo pid=,command= | awk '/[Cc]:.windows.system32/ {print $1}' | tr '\n' ' '; }
srvpid() { ps -axo pid=,command= | awk -v w="$WINESERVER" '$2==w {print $1; exit}'; }
for i in $(seq 1 ${N:-10}); do
  marker=$S/.m-sigterm-$i; touch $marker; sleep 1
  $WINESERVER -p; sleep 1; arch -x86_64 $B/wine wineboot >/dev/null 2>&1
  arch -x86_64 $B/wine winver >/dev/null 2>&1 &
  pid=; for t in $(seq 1 40); do pid=$(ps -axo pid=,command= | awk '/[Ww]inver.exe/ {print $1; exit}'); [ -n "$pid" ] && break; sleep 0.5; done
  sleep 3; srv=$(srvpid)
  [ -z "$pid" ] && { echo "run $i: winver did not start"; continue; }
  kill -TERM $pid; sleep 5
  if [ -n "$srv" ] && kill -0 $srv 2>/dev/null; then st=alive; else st=GONE; fi
  rep=$(find ~/Library/Logs/DiagnosticReports -name 'wineserver*' -newer $marker 2>/dev/null | head -1)
  echo "run $i: winver $pid, wineserver $srv -> $st ${rep:+crash report $rep}"
  [ $st = GONE ] && echo "  orphans: $(sys)"
  $WINESERVER -k 2>/dev/null; sleep 2; o=$(sys); [ -n "${o// /}" ] && kill -9 $o 2>/dev/null; sleep 1
done
