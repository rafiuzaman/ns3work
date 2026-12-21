#!/bin/bash
# p7_build2.sh -- copy vec2-iim.cc (vec-iim.cc + the learned policies dqn/gym, 15 Dec 2026) into OUR ns-3 (never
# ~/ns3/ns-3.48, which belongs to the IDS project) and build it as its own program, so that vec-iim stays as it was.
# The gym policy needs the ns3-ai module (contrib/ai); without it vec2-iim still builds and runs dqn (inline).
set -u
NS3=${NS3DIR:-$HOME/ns-allinone-3.48/ns-3.48}
SRC=/mnt/hgfs/gdrive/src/p7
cd "$NS3" || { echo "no ns-3 at $NS3"; exit 5; }
case "$NS3" in */ns3/ns-3.48) echo "refusing to build in the IDS project's ns-3"; exit 6;; esac
MODS=$(grep '^NS3_ENABLED_MODULES:' cmake-cache/CMakeCache.txt 2>/dev/null | cut -d= -f2)
if [ -n "$MODS" ] && ! echo ";$MODS;" | grep -q ';olsr;'; then
  echo "adding olsr to the enabled modules ($MODS)"
  ( cd cmake-cache && cmake -DNS3_ENABLED_MODULES="$MODS;olsr" .. > /dev/null ) || { echo "cmake re-run failed"; exit 6; }
fi
cmp -s "$SRC/vec2-iim.cc" scratch/vec2-iim.cc || cp "$SRC/vec2-iim.cc" scratch/vec2-iim.cc
( cd cmake-cache && cmake .. > /dev/null ) || { echo "cmake re-run failed"; exit 6; }
cmake --build cmake-cache -j "$(nproc)" --target scratch_vec2-iim 2>&1 | grep -E "error|Error|FAILED" | head -40
B=$(ls build/scratch/ns3.48-vec2-iim-* 2>/dev/null | head -1)
[ -n "$B" ] || { echo "vec2-iim did not build"; exit 7; }
gym=no; LD_LIBRARY_PATH=$NS3/build/lib ldd "$B" | grep -q 'libns3[.0-9]*-ai' && gym=yes
echo "built $B md5 $(md5sum < "$SRC/vec2-iim.cc" | cut -c1-12) gym $gym"
