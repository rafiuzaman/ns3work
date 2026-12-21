#!/bin/bash
# p7_hyd_map.sh OUTDIR
#   Paper 7: fetch one OpenStreetMap extract of central Hyderabad (about 2 x 2 km around Lakdikapul, Khairatabad and
#   Somajiguda; bbox lon 78.455-78.474, lat 17.400-17.418) from the Overpass API (Rafi approved the download, 7 Dec 2026),
#   build the SUMO network, and choose the RSU sites. RSU sites: 4 junctions on the busiest roads (most incoming lanes,
#   then highest speed), at least 600 m apart; written to OUTDIR/hyd-rsu.txt as x:y;x:y;... in network coordinates,
#   with the area size in OUTDIR/hyd-area.txt (X Y).
set -u
OUT=$1; mkdir -p "$OUT"
export SUMO_HOME=$HOME/sumo-pkg/sumo; export PATH="$SUMO_HOME/bin:$PATH"; TOOLS=$SUMO_HOME/tools
BBOX="78.455,17.400,78.474,17.418"
if [ ! -s "$OUT/hyd.osm" ]; then
  curl -sS --fail --max-time 300 -o "$OUT/hyd.osm.part" "https://overpass-api.de/api/map?bbox=$BBOX" \
    && mv "$OUT/hyd.osm.part" "$OUT/hyd.osm" || { echo "download failed"; exit 2; }
fi
echo "hyd.osm $(stat -c %s "$OUT/hyd.osm") bytes, $(grep -c '<way ' "$OUT/hyd.osm") ways"
bash "$(dirname "$0")/p7_traces.sh" hyd "$OUT" 1 20 30 > /dev/null 2>&1   # builds hyd.net.xml once
[ -s "$OUT/hyd2.net.xml" ] || { echo "network not built"; tail -5 "$OUT/hyd-netconvert.log"; exit 3; }
PYTHONPATH=$TOOLS /usr/bin/python3 - "$OUT" <<'PY'
import sys, sumolib, math
out = sys.argv[1]
net = sumolib.net.readNet(out + '/hyd2.net.xml')
xmin, ymin, xmax, ymax = net.getBoundary()
cands = []
for n in net.getNodes():
    inc = n.getIncoming()
    if len(inc) < 3:
        continue
    lanes = sum(e.getLaneNumber() for e in inc)
    speed = max(e.getSpeed() for e in inc)
    x, y = n.getCoord()
    if not (xmin + 150 <= x <= xmax - 150 and ymin + 150 <= y <= ymax - 150):
        continue
    cands.append((lanes, speed, x, y))
cands.sort(reverse=True)
sites = []
for lanes, speed, x, y in cands:
    if all(math.hypot(x - a, y - b) >= 600 for a, b in sites):
        sites.append((x, y))
    if len(sites) == 4:
        break
open(out + '/hyd-rsu.txt', 'w').write(';'.join(f'{x - xmin:.0f}:{y - ymin:.0f}' for x, y in sites) + '\n')
open(out + '/hyd-area.txt', 'w').write(f'{xmax - xmin:.0f} {ymax - ymin:.0f} {xmin:.1f} {ymin:.1f}\n')
print('area', round(xmax - xmin), 'x', round(ymax - ymin), 'm; RSU sites', sites, 'from', len(cands), 'junctions')
PY
