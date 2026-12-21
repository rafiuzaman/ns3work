#!/bin/bash
# p7_dqn_eval_body.sh -- Paper 7: evaluation of the learned variant ALAS-DQN (policy dqn, 15 Dec 2026), the 11th policy
# of the main study (220 runs), on exactly the configurations and seeds of the other policies (reporting seeds 11-20):
#   C  core: {grid n60, grid n100, hyd n100, hyd n150} x {eq, het} x rho {0.6, 0.9} x 10 seeds   (160)
#   N  grid n150, het, rho 0.9                                                                   (10)
#   S  shadowing 8 dB, grid n100, het, rho 0.6 and 0.9                                           (20)
#   R  AODV, grid n100, het, rho 0.9                                                             (10)
#   D  deadline 2 s and 4 s, grid n100, het, rho 0.9 (subset D, p7_extra_body.sh)                (20)
# The run lines are the main study's lines (p7_main_body.sh) with "--policy=dqn --model=M" and ALAS's tuned
# advertisement settings; the results go to results/p7/main/runs with the other policies.
# Needs: HOSTTAG, PARALLEL, SLICE, NEXTJOB (@NOW@ = IST time of re-queuing), optional SEEDS and DEADLINE.
set -u
if [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ]; then echo "past the deadline; nothing started"; exit 0; fi
export DEADLINE=${DEADLINE:-}
G=/mnt/hgfs/gdrive; SRC=$G/src/p7; OUT=$G/results/p7/main; TR=$G/results/p7/traces; D=$G/results/p7/dqn
M=$D/dqn-q.txt
[ -s "$D/FINAL" ] && [ -s "$M" ] || { echo "no final model yet ($D/FINAL)"; exit 3; }
[ -s "$G/results/p7/tune/tuned.env" ] || { echo "no tuned.env"; exit 3; }
source "$G/results/p7/tune/tuned.env"
bash "$SRC/p7_build2.sh" || exit 2
export VECPROG=vec2-iim
SEEDS=${SEEDS:-"11 12 13 14 15 16 17 18 19 20"}
read HX HY _ < "$TR/hyd-area.txt"; HPOS=$(head -1 "$TR/hyd-rsu.txt")
GRIDP="--srvPos=250:250;750:250;250:750;750:750 --areaX=1000 --areaY=1000 --label=grid"
HYDP="--srvPos=$HPOS --areaX=$HX --areaY=$HY --label=hyd"
BASE="--workMean=2000 --deadline=3 --simTime=200 --nParts=1 --partSize=1400 --advTtl=4"
DQN="--policy=dqn --model=$M --theta=$AL_T --tMin=$AL_M --advInterval=2"
L=$D/list-dqn-${HOSTTAG// /_}.txt; TMP=$(mktemp); : > "$TMP"
line () { local id=$1 t=$2 nv=$3 mp=$4; shift 4; echo "$id --trace=$t --numVeh=$nv $mp $BASE $*" >> "$TMP"; }
nveh () { grep -o 'node_([0-9]*)' "$1" | sort -u | wc -l; }
for s in $SEEDS; do
  for md in grid:60 grid:100 hyd:100 hyd:150; do
    m=${md%:*}; n=${md#*:}; T=$TR/$m-n$n-s$s.tcl; [ -s "$T" ] || { echo "missing $T" >&2; continue; }
    nv=$(nveh "$T"); mp=$GRIDP; [ $m = hyd ] && mp=$HYDP
    for mix in eq het; do cm=1,1,1,1; [ $mix = het ] && cm=1,1,2,4
      for rho in 0.6 0.9; do
        line "C-$m-n$n-$mix-r$rho-dqn-s$s" "$T" "$nv" "$mp" $DQN --capMix=$cm --rho=$rho --channel=nakagami --RngRun=$s
      done
    done
  done
done
for s in $SEEDS; do
  T=$TR/grid-n150-s$s.tcl; nv=$(nveh "$T")
  line "N-grid-n150-het-r0.9-dqn-s$s" "$T" "$nv" "$GRIDP" $DQN --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s
  T=$TR/grid-n100-s$s.tcl; nv=$(nveh "$T")
  for rho in 0.6 0.9; do
    line "S-grid-n100-het-r$rho-dqn-s$s" "$T" "$nv" "$GRIDP" $DQN --capMix=1,1,2,4 --rho=$rho --channel=shadow --shadowSigma=8 --RngRun=$s
  done
  line "R-grid-n100-het-r0.9-dqn-s$s" "$T" "$nv" "$GRIDP" $DQN --routing=aodv --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s
  for d in 2 4; do   # subset D (p7_extra_body.sh): deadline sensitivity; --deadline replaces the 3 s of BASE
    echo "D-grid-n100-het-r0.9-d$d-dqn-s$s --trace=$T --numVeh=$nv $GRIDP ${BASE/--deadline=3/--deadline=$d} $DQN --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s" >> "$TMP"
  done
done
cp "$TMP" "$L.part" && mv -f "$L.part" "$L"
echo "$(wc -l < "$TMP") dqn runs listed (model $(md5sum < "$M" | cut -c1-12), theta $AL_T, tMin $AL_M)"
n0=$(ls "$OUT/runs"/*-dqn-*.out 2>/dev/null | wc -l)
res=$(bash "$SRC/p7_sweep2.sh" "$TMP" "$OUT/runs" "${SLICE:-120}" "$PARALLEL" | tail -1); echo "$res"
python3 "$SRC/p7_collect.py" "$OUT/runs" "$OUT/main-results.csv"
left=${res#left }; n1=$(ls "$OUT/runs"/*-dqn-*.out 2>/dev/null | wc -l); echo "finished this pass: $((n1 - n0))"
[ "$n1" -eq "$n0" ] && [ "$left" != 0 ] && [ "$(date +%s)" -lt "${DEADLINE:-9999999999}" ] && { echo "no progress in this pass; not re-queued"; exit 1; }
pastdl=0; [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ] && pastdl=1
if [ "$left" -gt 0 ] 2>/dev/null && [ -n "${NEXTJOB:-}" ] && [ ! -e "$G/STOP-p7" ] && [ $pastdl = 0 ]; then
  NJ=${NEXTJOB//@NOW@/$(TZ=Asia/Kolkata date +%Y%m%d-%H%M)}; cp "$0" "$NJ" && echo "continuation queued: $NJ"
elif [ "$left" = 0 ]; then echo "dqn evaluation done on $HOSTTAG $(date)" >> "$D/DONE-eval.txt"; fi
echo "== end $(date)"
