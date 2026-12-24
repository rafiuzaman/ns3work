#!/bin/bash
# build.sh NS3DIR [PROGRAM]   -- copies PROGRAM (default: the newest vecN-uav) into NS3DIR/scratch and builds it.
# NS3DIR is an ns-3.48 folder that has been configured, for instance with
#   ./ns3 configure --build-profile=optimized --enable-modules=olsr,aodv,wifi,mobility,applications,internet,propagation
set -eu
N=$(cd "$1" && pwd); H=$(cd "$(dirname "$0")/.." && pwd)
P=${2:-$(basename "$(ls "$H"/src/vec*-uav.cc | sort | tail -1)" .cc)}
cp "$H/src/$P.cc" "$N/scratch/"
cd "$N" && ./ns3 build "scratch/$P" > "$H/build.log" 2>&1 || { tail -20 "$H/build.log"; exit 1; }
B=$(ls "$N"/build/scratch/ns3.48-"$P"-* | head -1); echo "$B" > "$H/program.txt"
echo "built $B"
