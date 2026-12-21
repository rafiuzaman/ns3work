#!/bin/bash
# p7_extra_body.sh -- Paper 7, subset D (added 15 Dec 2026 when the experiments were reviewed against desk-rejection and
# reviewer risks): sensitivity to the task deadline. Grid, 100 vehicles, het capacities, rho 0.9, Nakagami, OLSR,
# deadline 2 s and 4 s (the main study uses 3 s), the key policies nearest ll wm p2c alas oracle with the settings tuned
# at 3 s (not re-tuned), reporting seeds 11-20: 2 x 6 x 10 = 120 runs. The dqn runs of this subset are in
# p7_dqn_eval_body.sh. Results in results/p7/main/runs (ids D-grid-n100-het-r0.9-d<deadline>-<policy>-s<seed>).
# Needs: HOSTTAG, PARALLEL, SLICE, NEXTJOB (@NOW@), optional SEEDS.
set -u
G=/mnt/hgfs/gdrive; SRC=$G/src/p7; OUT=$G/results/p7/main; TR=$G/results/p7/traces
source "$G/results/p7/tune/tuned.env"
bash "$SRC/p7_build.sh" || exit 2
SEEDS=${SEEDS:-"11 12 13 14 15 16 17 18 19 20"}
GRIDP="--srvPos=250:250;750:250;250:750;750:750 --areaX=1000 --areaY=1000 --label=grid"
BASED="--workMean=2000 --simTime=200 --nParts=1 --partSize=1400 --advTtl=4"
pol () {
  case $1 in
    nearest) echo "--policy=nearest --advInterval=$NEAR_I" ;;
    ll)      echo "--policy=ll --advInterval=$LL_I" ;;
    p2c)     echo "--policy=p2c --advInterval=$P2C_I" ;;
    wm)      echo "--policy=wm --wA=$WM_A --wB=$WM_B --advInterval=2" ;;
    alas)    echo "--policy=alas --theta=$AL_T --tMin=$AL_M --margin=$AL_G --advInterval=2" ;;
    oracle)  echo "--policy=oracle --margin=$AL_G" ;;
  esac
}
TMP=$(mktemp); : > "$TMP"
for s in $SEEDS; do
  T=$TR/grid-n100-s$s.tcl; nv=$(grep -o 'node_([0-9]*)' "$T" | sort -u | wc -l)
  for d in 2 4; do for p in nearest ll wm p2c alas oracle; do
    echo "D-grid-n100-het-r0.9-d$d-$p-s$s --trace=$T --numVeh=$nv $GRIDP $BASED --deadline=$d $(pol $p) --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s" >> "$TMP"
  done; done
done
L=$OUT/list-D-${HOSTTAG// /_}.txt; cp "$TMP" "$L.part" && mv -f "$L.part" "$L"
echo "$(wc -l < "$TMP") runs listed (subset D)"
n0=$(ls "$OUT/runs"/D-*.out 2>/dev/null | wc -l)
res=$(bash "$SRC/p7_sweep.sh" "$TMP" "$OUT/runs" "${SLICE:-60}" "$PARALLEL" | tail -1); echo "$res"
python3 "$SRC/p7_collect.py" "$OUT/runs" "$OUT/main-results.csv"
left=${res#left }; n1=$(ls "$OUT/runs"/D-*.out 2>/dev/null | wc -l); echo "finished this pass: $((n1 - n0))"
[ "$n1" -eq "$n0" ] && [ "$left" != 0 ] && { echo "no progress in this pass; not re-queued"; exit 1; }
if [ "$left" -gt 0 ] 2>/dev/null && [ -n "${NEXTJOB:-}" ] && [ ! -e "$G/STOP-p7" ]; then
  NJ=${NEXTJOB//@NOW@/$(TZ=Asia/Kolkata date +%Y%m%d-%H%M)}; cp "$0" "$NJ" && echo "continuation queued: $NJ"
elif [ "$left" = 0 ]; then echo "subset D done on $HOSTTAG $(date)" >> "$OUT/DONE-D.txt"; fi
echo "== end $(date)"
