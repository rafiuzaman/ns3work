#!/bin/bash
# run_list.sh LIST OUTDIR [JOBS] [REGEX]   -- repeats the runs of a list, or only those whose id matches REGEX. Resumable.
# LIST: one run per line, "<id> <arguments>"; @TRACES@ stands for work/traces. The characters | and ; in the arguments reach the
# program unchanged. A run is written to <id>.out.tmp and renamed to <id>.out only when it holds a RESULT line, so a stopped
# machine loses only the runs in progress. Start the script again to continue.
set -u
H=$(cd "$(dirname "$0")/.." && pwd); LIST=$1; export OUT=$2; J=${3:-2}; R=${4:-.}; mkdir -p "$OUT"
export PROG=$(cat "$H/program.txt"); N=$(dirname "$(dirname "$(dirname "$PROG")")"); export LD_LIBRARY_PATH="$N/build/lib:${LD_LIBRARY_PATH:-}"
one () {
    id=$1; shift; o=$OUT/$id.out
    grep -q '^RESULT,' "$o" 2>/dev/null && return 0
    s=$(date +%s); "$PROG" "$@" > "$o.tmp" 2> "$OUT/$id.err"; rc=$?
    echo "WALL,$id,$(( $(date +%s) - s ))" >> "$o.tmp"
    if [ $rc = 0 ] && grep -q '^RESULT,' "$o.tmp"; then mv "$o.tmp" "$o"; rm -f "$OUT/$id.err"; echo "$id done"; else echo "$id FAILED, see $OUT/$id.err"; fi
}
export -f one
sed "s#@TRACES@#$H/work/traces#g" "$LIST" | awk -v r="$R" '$1 ~ r' | xargs -P "$J" -L 1 bash -c 'one "$@"' _
