#!/bin/bash
# p7_tune_body2.sh = p7_tune_body.sh with the 10 Dec list fix (local list); a copy, because VM 24 was still executing p7_tune_body.sh.
# p7_tune_body.sh -- Paper 7 tuning on seeds 101-103 (disjoint from the pilot 201-210 and the reporting seeds 11-20).
# Grid map, 100 vehicles, capacity mixes eq and het, rho 0.6 and 0.9, Nakagami, OLSR, 200 s simulated.
# Configurations (25): nearest at advertisement interval 2/5 s; ll and p2c at 1/2/5 s; wm wA x wB in {0.5,1,2}^2 at 2 s;
# alas theta {0.3,0.6} x tMin {1,2} s x margin {0.03,0.08}. 25 x 4 cells x 3 seeds = 300 runs.
# Selection rule (fixed before the runs): highest mean on-time share over the 12 tuning cells; configurations within
# 0.5 points of the best are tied, and the tie goes to the lowest advertisement traffic (advKBps).
set -u
G=/mnt/hgfs/gdrive; SRC=$G/src/p7; OUT=$G/results/p7/tune; mkdir -p "$OUT/runs"
bash "$SRC/p7_build.sh" || exit 2
export SUMO_HOME=$HOME/sumo-pkg/sumo
TR=$G/results/p7/traces
GRID="--srvPos=250:250;750:250;250:750;750:750 --areaX=1000 --areaY=1000"
BASE="--workMean=2000 --deadline=3 --simTime=200 --nParts=1 --partSize=1400 --channel=nakagami --advTtl=4"
L=$(mktemp)   # local list (see p7_main_body.sh, 10 Dec: NUL padding on the shared folder)
cfgs () {
  for i in 2 5; do echo "nearest-i$i --policy=nearest --advInterval=$i"; done
  for p in ll p2c; do for i in 1 2 5; do echo "$p-i$i --policy=$p --advInterval=$i"; done; done
  for a in 0.5 1 2; do for b in 0.5 1 2; do echo "wm-a$a-b$b --policy=wm --wA=$a --wB=$b --advInterval=2"; done; done
  for t in 0.3 0.6; do for m in 1 2; do for g in 0.03 0.08; do
    echo "alas-t$t-m$m-g$g --policy=alas --theta=$t --tMin=$m --margin=$g --advInterval=2"; done; done; done
}
for s in $SEEDS; do
  T=$TR/grid-n100-s$s.tcl
  [ -s "$T" ] || bash "$SRC/p7_traces.sh" grid "$TR" "$s" 100 220 >&2
  [ -s "$T" ] || { echo "trace $T missing"; continue; }
  nv=$(grep -o 'node_([0-9]*)' "$T" | sort -u | wc -l)
  for mix in eq het; do cm=1,1,1,1; [ $mix = het ] && cm=1,1,2,4
    for rho in 0.6 0.9; do cfgs | while read -r name args; do
      echo "T-n100-$mix-r$rho-$name-s$s $args --trace=$T --numVeh=$nv $GRID $BASE --capMix=$cm --rho=$rho --RngRun=$s --label=grid"
    done; done
  done
done >> "$L"
echo "$(wc -l < "$L") runs listed"; cp "$L" "$OUT/list-${HOSTTAG// /_}.txt.part" && mv -f "$OUT/list-${HOSTTAG// /_}.txt.part" "$OUT/list-${HOSTTAG// /_}.txt"
n0=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l)
res=$(bash "$SRC/p7_sweep.sh" "$L" "$OUT/runs" "${SLICE:-140}" "$PARALLEL" | tail -1); echo "$res"
python3 "$SRC/p7_collect.py" "$OUT/runs" "$OUT/tune-results.csv"
left=${res#left }; n1=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l); echo "finished this pass: $((n1 - n0))"
[ "$n1" -eq "$n0" ] && [ "$left" != 0 ] && { echo "no progress in this pass; not re-queued"; exit 1; }
if [ "$left" -gt 0 ] 2>/dev/null && [ -n "${NEXTJOB:-}" ] && [ ! -e "$G/STOP-p7" ]; then cp "$0" "$NEXTJOB" && echo "continuation queued: $NEXTJOB"
elif [ "$left" = 0 ]; then echo "tuning done on $HOSTTAG $(date)" >> "$OUT/DONE.txt"; fi
echo "== end $(date)"
