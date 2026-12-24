# Placement and movement of UAV relays for vehicular edge access in RSU coverage holes

Code and data for the paper "Placement and Movement of UAV Relays for Vehicular Edge Access in Roadside Unit Coverage Holes"
(Rafi U Zaman et al.). Vehicles send computing tasks over multi-hop IEEE 802.11p to edge servers at roadside units (RSUs). UAVs that
hover or move act as relays where the RSUs do not reach. The main result of a run is the share of tasks whose result is back in time.

## Contents
| Folder | What it holds |
|---|---|
| `src/` | The ns-3.48 programs. Each version adds one thing and gives the same results as the one before for the older settings: `vec4-uav.cc` (fixed, chase, aura, oracle, timetable), `vec5-uav.cc` (+ swarm), `vec6-uav.cc` (+ timetable with wrong times), `vec7-uav.cc` (+ chase with connected coverage as its goal). The lists `main1` and `shiftpilot` were run with the version before `vec4`, which had no timetable. **The newest version repeats the runs of all versions:** 16 runs from 11 of the 12 lists were repeated with `vec7-uav.cc`, all identical. `MD5.txt`: the files here differ from those used for the runs only in comments and help texts. |
| `lists/` | One line per run: `<run id> <program arguments>`. `@TRACES@` stands for the trace folder. |
| `runs/` | The output of every run, one archive per list, one text file per run. |
| `results/` | `all-runs.csv` (one row per run, all fields) and the output of the analysis scripts. |
| `traces/` | SUMO vehicle traces in ns-2 mobility format (`.tar.xz`). |
| `map/` | The Hyderabad road network (SUMO format, from OpenStreetMap). |
| `planner/` | `p27_hover.c` and `p27_hover2.c` plan hover points from past traffic (the second can select time windows); `plans-*.txt` hold their output. |
| `tools/` | Unpack, build, repeat runs, compare them with the stored ones, and make new traces (`p27_shift.py`). |
| `analysis/` | Two analyses that were written independently of each other: `a_*.py` and `b_*.py`. `paper_tables.py` makes Tables 4 to 8, A.1 and A.2 of the paper, and `paper_figures.py` makes the result plots (Figs. 5 to 8). |

## Repeat one run and check it
Tested with ns-3.48, gcc 13.3, Python 3.13, numpy 2.5.3, pandas 3.0.5 and scipy 1.18.1 on Ubuntu.

1. Get ns-3.48 and configure it:
   `./ns3 configure --build-profile=optimized --enable-modules=olsr,aodv,wifi,mobility,applications,internet,propagation`
2. In this folder:
```
tools/unpack.sh
tools/build.sh /path/to/ns-3.48
tools/run_list.sh lists/evalT2d.list work/new/evalT2d 1 '^911-2d.p300-k1.tt$'
python3 tools/compare.py work/new/evalT2d work/runs/evalT2d
```
The last command must print `identical 1, different 0`: the `RESULT` line (all counts and delays) is the same, digit by digit. The
run takes about 3 minutes. The expected line begins `RESULT,nearest,olsr,2dp300,` and has 2470 generated tasks and 945 on time.
Only `WALL` (run time) and `DECISION` (computing time) depend on the machine.

To repeat a whole list, leave out the pattern: `tools/run_list.sh lists/eval2d.list work/new/eval2d 2`. A stopped list continues when it
is started again. The runs of 1,200 s take 2 to 3 minutes each, those of 1,800 s about 5 minutes.

## Repeat the tables
```
cd analysis
python3 a_fixed.py;  python3 a_losses.py;  python3 b_fixed.py ../runs/main1.tgz                       # fixed relays
python3 a_moving.py 2d ../work/runs/eval2d ../work/runs/evalT2d                                       # two districts
python3 a_moving.py 3d ../work/runs/eval3d ../work/runs/evalT3d                                       # three districts
python3 a_wrong_times.py;  python3 a_tuning.py;  python3 b_moving.py ../results
python3 a_goal.py                                                                                     # chase with coverage as its goal
python3 paper_tables.py;  python3 paper_figures.py                                                    # tables and plots of the paper
```
The outputs are stored in `results/` (`out_*.txt`, `moving-*.csv`). The two analyses agree in every mean and every test (`cchase` is read by `a_goal.py` and `b_moving.py`). `a_losses.py` pools the two draws of a
trace, `b_fixed.py` averages them, so the shares of lost tasks can differ by 0.1 points.

## The run lists
| List | Runs | Traffic | Content |
|---|---|---|---|
| `main1` | 560 | steady, 200 s, traces 11-20, 2 draws each | Fixed relays: 0 to 5 UAVs, three planning methods, and subsets with other numbers of vehicles and RSUs, load, air range, and a grid map |
| `eval2d` | 210 | two districts, 1,200 s, traces 911-920 | No UAV; fixed, oracle and jump with 1 and 2 UAVs; the demand changes district every 600 s, every 300 s or never |
| `evalT2d` | 220 | the same | The tuned policies aura, chase, swarm, timetable |
| `eval3d`, `evalT3d` | 140 + 160 | three districts, 1,800 s, traces 911-920 | The same policies; changes every 600 or 300 s |
| `evalE2d`, `evalE3d` | 40 + 40 | as above | **Added afterwards:** timetable with departures 60 to 120 s early or late |
| `evalC2d`, `evalC3d` | 60 + 40 | as above | **Added afterwards:** chase with only its goal changed (`cchase`) |
| `shiftpilot`, `tune2`, `tune3` | 132 + 90 + 18 | two districts, traces 901-903 | Pilot and tuning. These traces are never used as evidence. The three-district traces 901-903 served only to plan hover points |

The comparison of air ranges (400 and 600 m against 500 m, in `main1`) was also added afterwards. All other comparisons and their
families for the Holm correction were fixed before the evaluation runs were read.

**Run names.** `base-k3.cover-s11-d1` = subset, setting (3 UAVs, `cover` = planned by expected delivery, `kmeans`, `spread` = even
grid), trace, draw. `911-2d.p300-k1.tt` = trace, districts, time between changes (`p0` = never), number of UAVs, policy.

| Policy | Meaning | Setting (chosen on the tuning traces) |
|---|---|---|
| `none`, `fixed` | no UAV; UAVs at points planned in advance from the tuning traces | |
| `tt` | timetable: one planned set of points per phase, known times of change, no reports | leaves half a flight time early |
| `chase` | flies to the points with the largest expected delivery, from the latest position reports | every 10 s |
| `aura` | as chase, with projected positions; moves only if the gain exceeds a margin and the loss while flying | every 10 s, margin 0.5 vehicles |
| `swarm` | our own coverage-seeking planner; it is not a copy of a published method | every 30 s |
| `cchase` | as chase, but every connected vehicle counts the same, whatever its number of hops | every 10 s, not tuned again |
| `oracle`, `jump` | references: true positions; `jump` also flies in almost no time | every 10 s |
| `tterr` | `tt` with wrong departure times | |

For a given trace and draw, every setting has exactly the same tasks; this was checked in all evaluation lists.

## Output of a run
`RESULTHDR` names the fields of `RESULT`. Fates of the tasks: `generated = noServer + sent`, `sent = arrived + lostUpload`,
`arrived = expired + served`, `served = resultRx + lostResult`, and `onTime` is the part of `resultRx` within the deadline.
`UAVRES`: `cov` = share of vehicles covered within 4 hops, `val` = expected delivery, `uavKm` = distance flown by all UAVs.
`TTERR`: error of each departure time (`tterr` only). `UPLOADBYHOP`: arrived/sent tasks by hop count.

## Make new traces and plans
- `SUMO_HOME=... python3 tools/p27_shift.py NET OUT.tcl SEED 60 600 1220` makes a trace in which the busy district changes every 600 s
  (SUMO 1.28.0; unpack `map/hyderabad.net.xml.gz` first). With `DIST` (`x:y,x:y,...`) the centres of the districts can be
  chosen; the default is the two districts of the study. The three districts of the second layout are `DIST=950:1650,1800:1300,1100:800`
  with traces of 1,820 s; they are in `traces/`. The traces are 20 s longer than the runs. The trace of seed 911 with three districts was
  made again with this command as a check (up to 1,800 s) and is identical to the stored one.
- The fixed plan for two districts was computed from the tuning traces with and without shifts together.
- The steady traces were made with the scripts in branch `paper7-vec` of this repository.
- `gcc -O2 -o hover planner/p27_hover2.c -lm`, then
  `TEND=1200 ./hover 60 "1006:2126;1836:915;1877:1853" 2801 3864 2 trace1.tcl trace2.tcl ...` prints the hover points.

## License
Code: GPL version 2. Data: CC BY 4.0. Road network: ODbL 1.0, map data from OpenStreetMap contributors. See `LICENSE.md`.
