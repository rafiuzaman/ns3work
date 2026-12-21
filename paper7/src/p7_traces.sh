#!/bin/bash
# p7_traces.sh MAP OUTDIR SEED NVEH [SIMTIME]
#   Paper 7 vehicle traces with SUMO (~/sumo-pkg on VM 24 and VM LP). MAP:
#   grid : 4 x 4 blocks of 250 m (1000 x 1000 m), one lane each way, 50 km/h; demand concentrated on the north-east
#          quadrant (a busy district): edges there weigh 3 in the source, destination and via weights of randomTrips.
#   hyd  : OpenStreetMap extract of central Hyderabad (OUTDIR/hyd.osm, fetched by p7_hyd_map.sh); passenger roads only;
#          trips weighted towards faster, wider roads (--speed-exponent 2 --lanes), so arterials carry more traffic.
#   All vehicles depart in the first 20 s on long routes (25 via points), so the population stays about constant.
#   Output: OUTDIR/MAP-nNVEH-sSEED.tcl (ns-2 mobility, node ids 0..NVEH-1) and a line in OUTDIR/MAP-info.txt.
set -u
MAP=$1; OUT=$2; SEED=$3; N=$4; T=${5:-220}
export SUMO_HOME=$HOME/sumo-pkg/sumo; export PATH="$SUMO_HOME/bin:$PATH"
PY=/usr/bin/python3; TOOLS=$SUMO_HOME/tools
mkdir -p "$OUT"; W=$(mktemp -d); cd "$W" || exit 5
NET=$OUT/$MAP.net.xml; [ "$MAP" = hyd ] && NET=$OUT/hyd2.net.xml
if [ "$MAP" = grid ]; then
  [ -s "$NET" ] || netgenerate --grid --grid.number=5 --grid.length=250 --default.lanenumber=1 \
      --default.speed=13.89 --no-turnarounds false -o "$NET" > /dev/null
  if [ ! -s "$OUT/grid-w.src.xml" ]; then
    PYTHONPATH=$TOOLS "$PY" - "$NET" "$OUT/grid-w" <<'PY'
import sys, sumolib
net = sumolib.net.readNet(sys.argv[1])
xmin, ymin, xmax, ymax = net.getBoundary()
mx, my = (xmin + xmax) / 2, (ymin + ymax) / 2
rows = []
for e in net.getEdges():
    (x1, y1), (x2, y2) = e.getFromNode().getCoord(), e.getToNode().getCoord()
    w = 3.0 if (x1 + x2) / 2 >= mx and (y1 + y2) / 2 >= my else 1.0
    rows.append(f'    <edge id="{e.getID()}" value="{w}"/>')
body = '<edgedata>\n  <interval begin="0" end="100000">\n' + '\n'.join(rows) + '\n  </interval>\n</edgedata>\n'
for k in ('src', 'dst', 'via'):
    open(f'{sys.argv[2]}.{k}.xml', 'w').write(body)
PY
  fi
  EXTRA="--weights-prefix $OUT/grid-w"
elif [ "$MAP" = hyd ]; then
  [ -s "$OUT/hyd.osm" ] || { echo "no $OUT/hyd.osm (run p7_hyd_map.sh first)"; exit 6; }
  # 9 Dec: crop to the requested bbox (the OSM API returns whole ways, which gave 2.8 x 3.9 km) and keep only the
  # largest connected piece; the first network gave 0-2 valid trips per trace
  [ -s "$NET" ] || netconvert --osm-files "$OUT/hyd.osm" --keep-edges.by-vclass passenger \
      --keep-edges.in-geo-boundary 78.455,17.400,78.474,17.418 --keep-edges.components 1 --remove-edges.isolated \
      --geometry.remove --roundabouts.guess --ramps.guess --junctions.join --tls.guess-signals --tls.join \
      --no-turnarounds false -o "$NET" > "$OUT/hyd-netconvert.log" 2>&1
  [ -s "$NET" ] || { echo "netconvert failed"; tail -5 "$OUT/hyd-netconvert.log"; exit 7; }
  EXTRA="--speed-exponent 2 --lanes"; INTER=8
else
  echo "unknown map $MAP"; exit 4
fi
P=$("$PY" -c "print(20.0/$N)")
TR=$OUT/$MAP-n$N-s$SEED.tcl
# 10 Dec: randomTrips --validate can drop most trips on the Hyderabad network (seed 201 gave 10 of 100 vehicles), so
# a trace with fewer than 95% of the vehicles is made again with another trip seed (SEED + 1000 k, k = 1..3); the best
# attempt is kept and the trip seed used is logged.
best=-1; used=""
for k in ${KS:-0 1 2 3}; do   # KS: other attempts (11 Dec: hyd n100 s19 needed more)
  ts=$((SEED + 1000 * k))
  "$PY" "$TOOLS/randomTrips.py" -n "$NET" -b 0 -e 20 -p "$P" --seed "$ts" --intermediate ${INTER:-25} --fringe-factor 1 \
      $EXTRA -o trips.xml -r rou.xml --validate > rt.log 2>&1
  sumo -n "$NET" -r rou.xml --begin 0 --end "$T" --step-length 1 --seed "$ts" --fcd-output fcd.xml \
      --no-step-log true --no-warnings true --time-to-teleport -1 > sumo.log 2>&1
  "$PY" "$TOOLS/traceExporter.py" --fcd-input fcd.xml --ns2mobility-output cand.tcl > /dev/null 2>&1
  n=$(grep -o 'node_([0-9]*)' cand.tcl 2>/dev/null | sort -u | wc -l)
  if [ "$n" -gt "$best" ]; then best=$n; used=$ts; cp cand.tcl best.tcl; fi
  [ $((n * 100)) -ge $((N * 95)) ] && break
done
cp best.tcl "$TR.part" && mv "$TR.part" "$TR"
echo "$MAP n$N s$SEED vehicles $best lines $(wc -l < "$TR") tripseed $used" | tee -a "$OUT/$MAP-info.txt" >&2
rm -rf "$W"
