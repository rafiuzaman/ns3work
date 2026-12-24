# LoRaWAN recovery after a power cut: simulator, settings and per-run results

All mains-powered devices of a LoRaWAN network lose their session in a power cut and must join again at the same
time. The program follows every join request and every reply for 24 h and measures how long the network needs until
95% of the devices are back, for nine retry schedules, European and Indian airtime limits, different network sizes,
gateway numbers, random start times and random parts of the retry timer.

The study is under review, so this page does not give its title or the journal. They will be added after a decision.

## Content
| Folder | Content |
|---|---|
| `src/joinstorm2.cc` | event simulator used for the main study and the extra block (C++17, no other library) |
| `src/joinstorm.cc` | earlier version, used for the pilot only |
| `src/settings_main.py` | the 564 settings and the layout seeds of the main study, fixed before the runs |
| `src/settings_extra.py` | the 180 settings of the extra block, added after the main results had been read |
| `src/run.py` | repeats runs and compares them with the stored results |
| `analysis/analyse.py` | rebuilds summaries, paired differences, intervals and tests from the per-run results |
| `results/main` | 16,920 runs (564 settings x 30 layouts), one line per run; the same runs with join curves (joined devices every 15 min); summary; paired tests; result of the start-time formula, which did not pass its own test |
| `results/extra` | 5,400 runs (180 settings x 30 layouts) in the same form |
| `results/pilot` | pilot runs, used for planning only and not reported as results |
| `results/check_published_model` | joining times of the public MATLAB model of Mikhaylov (2021), run by us in GNU Octave, against which the simulator was checked |

## Repeat the results
Needs g++, Python 3.9 or later, numpy, pandas and scipy (used here: scipy 1.18).

    cd src
    python3 run.py check 40     # 40 runs drawn at random, a few seconds
    python3 run.py main         # all runs of the main study
    python3 run.py extra        # all runs of the extra block
    cd ../analysis
    python3 analyse.py

Every run is fixed by its settings and its layout seed, so the numbers must agree with the stored ones.

One run by hand, after `g++ -O3 -march=native -o js2 joinstorm2.cc`:

    ./js2 seed=301 region=EU n=3000 g=4 R=8000 pol=tts H=24 bo=paced dr=up spread=1800

## Reading the results
- `t95`: minutes until 95% of the devices have joined; -1 = not reached within 24 h (counted as 24 h in the tests).
- `h1`, `h3`, `h12`: share of devices back after 1, 3 and 12 h. `cv`: devices back at every quarter of an hour.
- `sent`, `heard`, `ans`: join requests sent, received by at least one gateway, answered.
- Names of settings, for instance `even7|EU|3000|0|30`: schedule, region, devices, gateways still off, random start in min.
- Tests: Wilcoxon signed-rank test, zero differences kept (Pratt), normal approximation, Holm within each block.
  Differences are rounded to nine decimals first, so that equal differences count as ties.

## License
Code: MIT. Results: CC BY 4.0.
