#!/bin/bash
# Build the DRL-GS simulation program (legato-iim.cc) inside an ns-3.48 tree.
# Usage: NS3DIR=~/ns-allinone-3.48/ns-3.48 ./build.sh
# For training, the ns3-ai module (contrib/ai) must be installed; evaluation of a trained model does not need it.
set -eu
NS3=${NS3DIR:-$HOME/ns-allinone-3.48/ns-3.48}
HERE=$(cd "$(dirname "$0")" && pwd)
cp "$HERE/legato-iim.cc" "$NS3/scratch/legato-iim.cc"
cd "$NS3"
./ns3 configure --enable-examples > /dev/null
./ns3 build scratch/legato-iim
