#!/bin/bash
# p7_build.sh -- copy vec-iim.cc into OUR ns-3 (never ~/ns3/ns-3.48, which belongs to the IDS project) and build it.
# vec-iim needs the olsr module: if the build is configured with an explicit module list that lacks olsr, olsr is
# added to the list (the other modules and contrib/ns3-ai are left as they are).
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
cmp -s "$SRC/vec-iim.cc" scratch/vec-iim.cc || cp "$SRC/vec-iim.cc" scratch/vec-iim.cc
( cd cmake-cache && cmake .. > /dev/null ) || { echo "cmake re-run failed"; exit 6; }
cmake --build cmake-cache -j "$(nproc)" --target scratch_vec-iim 2>&1 | grep -E "error|Error|FAILED" | head -40
ls build/scratch/ns3.48-vec-iim-* >/dev/null 2>&1 || { echo "vec-iim did not build"; exit 7; }
ls build/lib/ | grep -q olsr || { echo "olsr library missing"; exit 8; }
echo "built $(ls build/scratch/ns3.48-vec-iim-*) md5 $(md5sum < "$SRC/vec-iim.cc" | cut -c1-12)"
