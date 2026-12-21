#!/bin/bash
# p7_dqn_eval_lp.sh -- Paper 7: VM LP's share of the ALAS-DQN evaluation (200 runs, policy dqn). Queued on VM LP by VM 24's
# job 072 as soon as the final model exists (results/p7/dqn/FINAL). Rafi, 15 Dec 2026: VM LP may be used freely in
# coordination with VM-22; laptop-safe: 3 runs at a time, slices of 60 runs (about 6 h at most), first come first served.
# Seeds in reverse order (20 down to 11), so VM LP and VM 24 (11 upwards) meet in the middle; finished runs are skipped.
# First it reruns one dqn run into results/p7/main/xcheck (cross-machine check of vec2-iim). Stop: vmshare\STOP-p7.
set -u
G=/mnt/hgfs/gdrive; M=$G/results/p7/main; D=$G/results/p7/dqn
NS3=$HOME/ns-allinone-3.48/ns-3.48
[ -s "$D/FINAL" ] || { echo "no final model"; exit 3; }
source $G/results/p7/tune/tuned.env
bash $G/src/p7/p7_build2.sh || exit 2
if [ ! -s "$M/xcheck/xcheck2-VM_LP.out" ]; then
  mkdir -p "$M/xcheck"; T=$G/results/p7/traces/grid-n60-s11.tcl; nv=$(grep -o 'node_([0-9]*)' "$T" | sort -u | wc -l)
  BIN=$(ls $NS3/build/scratch/ns3.48-vec2-iim-* | head -1)
  ( cd /tmp && LD_LIBRARY_PATH=$NS3/build/lib $BIN --trace=$T --numVeh=$nv "--srvPos=250:250;750:250;250:750;750:750" \
      --areaX=1000 --areaY=1000 --label=grid --workMean=2000 --deadline=3 --simTime=200 --nParts=1 --partSize=1400 \
      --advTtl=4 --policy=dqn --model=$D/dqn-q.txt --theta=$AL_T --tMin=$AL_M --advInterval=2 --capMix=1,1,2,4 \
      --rho=0.9 --channel=nakagami --RngRun=11 ) > "$M/xcheck/xcheck2-VM_LP.out" 2>&1
  echo "xcheck2 done: compare with runs/C-grid-n60-het-r0.9-dqn-s11.out"
fi
export HOSTTAG="VM LP" PARALLEL=3 SLICE=60 SEEDS="20 19 18 17 16 15 14 13 12 11"
export NEXTJOB=$G/vmlp/jobs/@NOW@-ns3-p7-dqn-eval-lp-cont.sh
source $G/src/p7/p7_dqn_eval_body.sh
