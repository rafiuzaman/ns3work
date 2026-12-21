#!/bin/bash
# p7_pilot_body.sh -- Paper 7 premise pilot (design note claude/paper7-design.md, A1b), shared by VM 24 and VM LP.
# Needs: SEEDS, PARALLEL, HOSTTAG, TRDIR (trace folder of this host), NEXTJOB (continuation file, optional);
# optional SKIPBUILD=1 with NS3DIR pointing at a prebuilt copy (VM 22, which cannot compile ns-3 programs).
# Matrix per seed: grid map x 2 densities (100, 150; 200 dropped on 8 Dec: 4-10x the run time of 100) x 2 capacity mixes (eq 1:1:1:1, het 1:1:2:4) x 2 loads
# (rho 0.6, 0.9) x 5 policies (nearest, ll with a 2 s interval, p2c, alas, oracle) = 40 runs; Nakagami channel,
# OLSR, 200 s simulated (statistics 30-190 s), deadline 3 s, mean work 2000 Mc, total capacity 12000 Mc/s.
set -u
# VM 22 is lent to us until Wed 9 Dec 2026, 12 noon: no new run starts after 11:00 IST (runs take at most about
# 25 min), and no continuation is queued after that time.
if [ "${HOSTTAG:-}" = "VM 22" ] && [ -z "${DEADLINE:-}" ]; then export DEADLINE=$(date -d '2026-12-09T11:00:00+05:30' +%s); fi
if [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ]; then echo "past the deadline of this lent machine; nothing started"; exit 0; fi
G=/mnt/hgfs/gdrive; SRC=$G/src/p7; OUT=$G/results/p7/pilot; mkdir -p "$OUT/runs" "$TRDIR"
if [ -n "${SKIPBUILD:-}" ]; then
  echo "using the prebuilt binary in ${NS3DIR:-?} (no build on this host)"
else
  bash "$SRC/p7_build.sh" || exit 2
fi
export SUMO_HOME=$HOME/sumo-pkg/sumo
GRID="--srvPos=250:250;750:250;250:750;750:750 --areaX=1000 --areaY=1000"
BASE="--workMean=2000 --deadline=3 --simTime=200 --nParts=1 --partSize=1400 --channel=nakagami --advInterval=2 --advTtl=4"
L=$OUT/list-${HOSTTAG// /_}.txt; : > "$L"
# VM 24 makes the n150 traces of all ten pilot seeds first (VM 22 has no SUMO and waits for them)
if [ "${HOSTTAG:-}" = "VM 24" ] && [ -x "$SUMO_HOME/bin/sumo" ]; then
  for s in 201 202 203 204 205 206 207 208 209 210; do
    [ -s "$TRDIR/grid-n150-s$s.tcl" ] || bash "$SRC/p7_traces.sh" grid "$TRDIR" "$s" 150 220
  done
fi
for s in $SEEDS; do
  for n in 100 150; do
    T=$TRDIR/grid-n$n-s$s.tcl
    [ -s "$T" ] || bash "$SRC/p7_traces.sh" grid "$TRDIR" "$s" "$n" 220
    [ -s "$T" ] || { echo "trace $T missing"; continue; }
    nv=$(grep -o 'node_([0-9]*)' "$T" | sort -u | wc -l)
    for mix in eq het; do
      cm=1,1,1,1; [ $mix = het ] && cm=1,1,2,4
      for rho in 0.6 0.9; do for p in nearest ll p2c alas oracle; do
        echo "P-n$n-$mix-r$rho-$p-s$s --policy=$p --trace=$T --numVeh=$nv $GRID $BASE --capMix=$cm --rho=$rho --RngRun=$s --label=grid" >> "$L"
      done; done
    done
  done
done
echo "$(wc -l < "$L") runs listed for $HOSTTAG"
n0=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l)
res=$(bash "$SRC/p7_sweep.sh" "$L" "$OUT/runs" "${SLICE:-160}" "$PARALLEL" | tail -1); echo "$res"
python3 "$SRC/p7_collect.py" "$OUT/runs" "$OUT/pilot-results.csv"
left=${res#left }; n1=$(ls "$OUT/runs"/*.out 2>/dev/null | wc -l); echo "finished this pass: $((n1 - n0))"
[ "$n1" -eq "$n0" ] && [ "$left" != 0 ] && [ "$(date +%s)" -lt "${DEADLINE:-9999999999}" ] && { echo "no progress in this pass (see ~/p7data/work/*.failed); not re-queued"; exit 1; }
pastdl=0; [ -n "${DEADLINE:-}" ] && [ "$(date +%s)" -ge "$DEADLINE" ] && pastdl=1
[ $pastdl = 1 ] && [ "$left" != 0 ] && echo "deadline reached with $left runs left on $HOSTTAG; not re-queued (they go to another machine)"
if [ "$left" -gt 0 ] 2>/dev/null && [ -n "${NEXTJOB:-}" ] && [ ! -e "$G/STOP-p7" ] && [ $pastdl = 0 ]; then cp "$0" "$NEXTJOB" && echo "continuation queued: $NEXTJOB"
elif [ "$left" = 0 ]; then echo "pilot part done on $HOSTTAG $(date)" >> "$OUT/DONE-${HOSTTAG// /_}.txt"; fi
echo "== end $(date)"
