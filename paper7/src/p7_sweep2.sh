#!/bin/bash
# p7_sweep.sh LIST RUNDIR MAXRUNS [JOBS]
#   (p7_sweep2.sh, 15 Dec 2026: = p7_sweep.sh with VECPROG naming the program, default vec-iim.)
#   Runs at most MAXRUNS unfinished lines of LIST (one run per line: <id> <vec-iim arguments>), JOBS at a time.
#   Laptop-safe: a run writes <id>.out.tmp in a local work folder and is copied to RUNDIR (on the shared folder) and
#   renamed only when it has finished, so a closed lid, a sleep or a power-off loses only the runs in progress.
#   No wall-clock timeouts (the clock jumps after a suspend); a runaway run is stopped by a CPU-time limit.
#   Prints the number of runs still unfinished on its last line ("left N").
set -u
DEADLINE=${DEADLINE:-}
LIST=$1; RUNDIR=$2; MAXRUNS=$3; J=${4:-2}
NS3=${NS3DIR:-$HOME/ns-allinone-3.48/ns-3.48}
BIN=$(ls "$NS3"/build/scratch/ns3.48-${VECPROG:-vec-iim}-* 2>/dev/null | head -1)
[ -x "$BIN" ] || { echo "vec-iim binary not found"; exit 3; }
export LD_LIBRARY_PATH="$NS3/build/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
STOP=/mnt/hgfs/gdrive/STOP-p7
LOCAL=$HOME/p7data/work; mkdir -p "$LOCAL" "$RUNDIR"
HOSTTAG=${HOSTTAG:-$(hostname)}
PROG=$RUNDIR/../progress-${HOSTTAG// /_}.txt
one () {
    id=$1; shift
    [ -e "$STOP" ] && return 0
    [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ] && return 0  # lent machine: no new run after the deadline
    grep -q '^RESULT,' "$RUNDIR/$id.out" 2>/dev/null && return 0
    t=$LOCAL/$id.out.tmp; s=$(date +%s)
    ( ulimit -t 21600; cd "$LOCAL" && "$BIN" "$@" ) > "$t" 2>&1
    rc=$?
    echo "WALL,$id,$(( $(date +%s) - s ))" >> "$t"; echo "HOST,$HOSTTAG" >> "$t"; echo "RC,$rc" >> "$t"
    if grep -q '^RESULT,' "$t"; then
        cp "$t" "$RUNDIR/$id.out.part" && mv "$RUNDIR/$id.out.part" "$RUNDIR/$id.out" && rm -f "$t"
        echo "$(date '+%F %T') done $id" >> "$PROG"
    else
        mv "$t" "$LOCAL/$id.failed"; echo "$(date '+%F %T') FAILED $id rc=$rc" >> "$PROG"
    fi
}
export -f one; export RUNDIR BIN STOP LOCAL HOSTTAG PROG DEADLINE
TODO=$LOCAL/todo.$$; : > "$TODO"
grep -v '^\s*#' "$LIST" | grep -v '^\s*$' | sed 's/[[:space:]]*$//' | while read -r id rest; do
    grep -q '^RESULT,' "$RUNDIR/$id.out" 2>/dev/null || echo "$id $rest"; done > "$TODO.all"
head -n "$MAXRUNS" "$TODO.all" > "$TODO"
echo "unfinished $(wc -l < "$TODO.all"), this slice $(wc -l < "$TODO"), parallel $J"
xargs -P "$J" -L 1 bash -c 'one "$@"' _ < "$TODO"
left=0; while read -r id _; do grep -q '^RESULT,' "$RUNDIR/$id.out" 2>/dev/null || left=$((left+1)); done < "$TODO.all"
rm -f "$TODO" "$TODO.all"
echo "left $left"
