#!/bin/bash
# p7_main_body.sh -- Paper 7 main study (Rafi, 10 Dec 2026: option B with Hyderabad at 100 and 150 vehicles).
# Reporting seeds 11-20 (disjoint from tuning 101-103 and pilot 201-210). Nakagami, OLSR, 200 s simulated, deadline 3 s,
# mean work 2000 Mc, total capacity 12000 Mc/s, advertisement TTL 4. Tuned settings from results/p7/tune/tuned.env.
#
# Core (C), 1,600 runs: 10 policies x {grid n60, grid n100, hyd n100, hyd n150} x mixes {eq, het} x rho {0.6, 0.9}
#   x 10 seeds. Policies: nearest, ll, wm, p2c, alas, alas without age / adapt / tie / rel (ablations), oracle.
#   (The DQN variant is added later as an 11th policy on the same configurations.)
# Subsets, 320 runs, grid, het: key policies K = nearest ll wm p2c alas oracle
#   N  grid n150, rho 0.9, K                                   (60)
#   S  shadowing (sigma 8 dB), n100, rho 0.6 and 0.9, K         (120)
#   R  AODV instead of OLSR, n100, rho 0.9, K                   (60)
#   W  trade-off sweep, n100, rho 0.9: ll interval 1/2/5/10 s, alas theta 0.15/0.3/0.6/1.2 s (80)
# Order: the core for every seed first (seed by seed, so complete paired sets accumulate), then the subsets.
# Needs: HOSTTAG, PARALLEL, SLICE, NEXTJOB (@NOW@ in it is replaced by the IST time of re-queuing, so a shared
# first-come-first-served queue such as VM LP's orders the continuation by when it was queued).
set -u
# Optional DEADLINE (epoch s, e.g. VM LP lent until Fri 11 Dec 15:30): no run starts after it and no continuation is queued.
if [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ]; then echo "past the deadline; nothing started"; exit 0; fi
export DEADLINE=${DEADLINE:-}
G=/mnt/hgfs/gdrive; SRC=$G/src/p7; OUT=$G/results/p7/main; TR=$G/results/p7/traces; mkdir -p "$OUT/runs"
[ -s "$G/results/p7/tune/tuned.env" ] || { echo "no tuned.env yet"; exit 3; }
source "$G/results/p7/tune/tuned.env"
bash "$SRC/p7_build.sh" || exit 2
export SUMO_HOME=$HOME/sumo-pkg/sumo
SEEDS=${SEEDS:-"11 12 13 14 15 16 17 18 19 20"}
for s in $SEEDS; do
  [ -n "${NOTRACES:-}" ] && break   # hosts that must not write traces (VM LP waits for VM 24's)
  for n in 60 100 150; do [ -s "$TR/grid-n$n-s$s.tcl" ] || bash "$SRC/p7_traces.sh" grid "$TR" "$s" "$n" 220 >&2; done
  for n in 100 150; do [ -s "$TR/hyd-n$n-s$s.tcl" ] || bash "$SRC/p7_traces.sh" hyd "$TR" "$s" "$n" 220 >&2; done
done
read HX HY _ < "$TR/hyd-area.txt"; HPOS=$(head -1 "$TR/hyd-rsu.txt")
GRIDP="--srvPos=250:250;750:250;250:750;750:750 --areaX=1000 --areaY=1000 --label=grid"
HYDP="--srvPos=$HPOS --areaX=$HX --areaY=$HY --label=hyd"
BASE="--workMean=2000 --deadline=3 --simTime=200 --nParts=1 --partSize=1400 --advTtl=4"
pol () {
  case $1 in
    nearest)    echo "--policy=nearest --advInterval=$NEAR_I" ;;
    ll)         echo "--policy=ll --advInterval=$LL_I" ;;
    p2c)        echo "--policy=p2c --advInterval=$P2C_I" ;;
    wm)         echo "--policy=wm --wA=$WM_A --wB=$WM_B --advInterval=2" ;;
    alas)       echo "--policy=alas --theta=$AL_T --tMin=$AL_M --margin=$AL_G --advInterval=2" ;;
    alas-noage|alas-noadapt|alas-notie|alas-norel)
                echo "--policy=alas --theta=$AL_T --tMin=$AL_M --margin=$AL_G --advInterval=2 --alasOff=${1#alas-no}" ;;
    oracle)     echo "--policy=oracle --margin=$AL_G" ;;
  esac
}
ALL="nearest ll wm p2c alas alas-noage alas-noadapt alas-notie alas-norel oracle"
KEY="nearest ll wm p2c alas oracle"
# 10 Dec: the list is built in a local file and copied once. Truncating and appending to a file on the VMware
# shared folder left NUL padding from the old, longer copy (VM LP's tuning list), which turned runs into empty ids.
L=$OUT/list-${HOSTTAG// /_}.txt; TMP=$(mktemp); : > "$TMP"
line () {  # id trace nveh mapparams extra...
  local id=$1 t=$2 nv=$3 mp=$4; shift 4
  echo "$id --trace=$t --numVeh=$nv $mp $BASE $*" >> "$TMP"
}
nveh () { grep -o 'node_([0-9]*)' "$1" | sort -u | wc -l; }
for s in $SEEDS; do
  for md in grid:60 grid:100 hyd:100 hyd:150; do
    m=${md%:*}; n=${md#*:}; T=$TR/$m-n$n-s$s.tcl; [ -s "$T" ] || { echo "missing $T" >&2; continue; }
    nv=$(nveh "$T"); mp=$GRIDP; [ $m = hyd ] && mp=$HYDP
    for mix in eq het; do cm=1,1,1,1; [ $mix = het ] && cm=1,1,2,4
      for rho in 0.6 0.9; do for p in $ALL; do
        line "C-$m-n$n-$mix-r$rho-$p-s$s" "$T" "$nv" "$mp" $(pol $p) --capMix=$cm --rho=$rho --channel=nakagami --RngRun=$s
      done; done
    done
  done
done
for s in $SEEDS; do
  T=$TR/grid-n150-s$s.tcl; nv=$(nveh "$T")
  for p in $KEY; do line "N-grid-n150-het-r0.9-$p-s$s" "$T" "$nv" "$GRIDP" $(pol $p) --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s; done
  T=$TR/grid-n100-s$s.tcl; nv=$(nveh "$T")
  for rho in 0.6 0.9; do for p in $KEY; do
    line "S-grid-n100-het-r$rho-$p-s$s" "$T" "$nv" "$GRIDP" $(pol $p) --capMix=1,1,2,4 --rho=$rho --channel=shadow --shadowSigma=8 --RngRun=$s
  done; done
  for p in $KEY; do line "R-grid-n100-het-r0.9-$p-s$s" "$T" "$nv" "$GRIDP" $(pol $p) --routing=aodv --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s; done
  for i in 1 2 5 10; do line "W-grid-n100-het-r0.9-ll-i$i-s$s" "$T" "$nv" "$GRIDP" --policy=ll --advInterval=$i --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s; done
  for t in 0.15 0.3 0.6 1.2; do line "W-grid-n100-het-r0.9-alas-t$t-s$s" "$T" "$nv" "$GRIDP" --policy=alas --theta=$t --tMin=$AL_M --margin=$AL_G --advInterval=2 --capMix=1,1,2,4 --rho=0.9 --channel=nakagami --RngRun=$s; done
done
cp "$TMP" "$L.part" && mv -f "$L.part" "$L"; LL=$TMP   # the sweep reads the local copy
echo "$(wc -l < "$L") runs listed (tuned: nearest $NEAR_I s, ll $LL_I s, p2c $P2C_I s, wm $WM_A/$WM_B, alas theta $AL_T tMin $AL_M margin $AL_G)"
n0=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l)
res=$(bash "$SRC/p7_sweep.sh" "$LL" "$OUT/runs" "${SLICE:-120}" "$PARALLEL" | tail -1); echo "$res"
python3 "$SRC/p7_collect.py" "$OUT/runs" "$OUT/main-results.csv"
left=${res#left }; n1=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l); echo "finished this pass: $((n1 - n0))"
[ "$n1" -eq "$n0" ] && [ "$left" != 0 ] && [ "$(date +%s)" -lt "${DEADLINE:-9999999999}" ] && { echo "no progress in this pass (see ~/p7data/work/*.failed); not re-queued"; exit 1; }
pastdl=0; [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ] && pastdl=1
[ $pastdl = 1 ] && echo "deadline reached on $HOSTTAG with $left runs left; not re-queued"
if [ "$left" -gt 0 ] 2>/dev/null && [ -n "${NEXTJOB:-}" ] && [ ! -e "$G/STOP-p7" ] && [ $pastdl = 0 ]; then NJ=${NEXTJOB//@NOW@/$(TZ=Asia/Kolkata date +%Y%m%d-%H%M)}; cp "$0" "$NJ" && echo "continuation queued: $NJ"
elif [ "$left" = 0 ]; then echo "main study done on $HOSTTAG $(date)" >> "$OUT/DONE.txt"; fi
echo "== end $(date)"
