# Generalization of deep reinforcement learning for Internet gateway selection

Code, trained models and data for the paper
"Generalization of Deep Reinforcement Learning for Internet Gateway Selection in Unseen Networks"
by Rafi U Zaman, Gouri R. Patil, Sayyada Hajera Begum, Mohammed Shabaz Hussain, Syeda Ambareen Rana and Mohammed Saleem Khan (in preparation).
Contact: rafi.u.zaman@mjcollege.ac.in

This branch (`paper18-drlgs`) of https://github.com/rafiuzaman/ns3work holds only the files of this paper.

In the code, DRL-GS is called "legato" (policy name `legato`, training policy `gym`).

## Contents

| Folder | Content |
|---|---|
| `code/legato-iim.cc` | ns-3.48 simulation program: IIM with heterogeneous backhauls, hybrid gateway discovery, delivery reports, all selection policies (minhop, wlb, modwlb, tuned, fbwlb, ucb, legato) |
| `code/legato_agent.py` | DQN training agent (NumPy) for the ns3-ai Gym interface; `--randomize 0.6 --speeds 1-5,1-5,2-10,3-15` gives regime R |
| `code/build.sh`, `code/run_example.sh` | build and example runs |
| `models/` | weights of the six Q-networks (F1-F3: fixed training; R1-R3: randomized training) and the four F1 ablation variants. Format: layer sizes, then W and b per layer, then input means and standard deviations |
| `data/evaluation_runs.csv` | all 7,530 evaluation runs (one row per run) |
| `data/held_count_runs.csv` | 360 runs of December 2026 in which the gateway-count input of the six models is held at 3 (settings gw4 and gw2, loads 2, 4 and 6, seeds 11-20) |
| `data/decision_logs/` | inputs of every valid gateway at every decision in 18 gw4 runs (load 4, seeds 11-13, count held at 3). Columns: decision, source, time (s), gateway index, inputs 1-14; the last input is the true count |
| `data/tuning_tuned_wlb.csv`, `data/tuning_fbwlb_ducb.csv` | grid-search runs used to tune the baselines (simulation runs 101-103) |
| `data/training_logs/` | per-episode training logs of all ten trained models |
| `analysis/paired_stats.py` | paired statistics (writes `analysis/stats.json`, included) |
| `analysis/held_count.py`, `analysis/decision_effect.py` | test of the cause of the failure with four gateways (`held_count.json`) and its effect on the decisions (`decision_effect.json`) |
| `analysis/result_figures.py`, `analysis/diagrams.py` | figures of the first version of the paper |

## evaluation_runs.csv

Key columns: `part` (M main comparison, A ablations, G unseen settings, S decision interval), `policy_label` (minhop, wlb, modwlb, tuned, fbwlb, ucb, F1-F3, R1-R3, abl_*), `setting` (equal, het, lossy, shift; gw2, gw4, mix, flap, n100, fast, fading, heavy; het-d1/het-d4/shift-d1/shift-d4 for part S), `mobility_label`, `load_pps`, `seed` (ns-3 RngRun 11-20). Runs with the same setting, mobility, load and seed are paired across policies.
The remaining columns are the simulator's RESULT fields: pdr (%), delayMs, gwSwitches, bhDrops, jainGw, fbSent, fbRelayed, gwCtrl, infUs (mean wall-clock time per DRL-GS decision, microseconds), share0-share3 (traffic share per gateway), and the run configuration.

## Notes

- `code/legato-iim.cc` has three options added in December 2026: `--fixValid=N` holds the gateway-count input of the learned policy at N, `--clipValid=N` caps it at N, and `--decLog=FILE` writes the inputs at every decision. With these options off, repeated runs gave the same results as before.
- **Label of the first training episode.** The ns3-ai environment starts its first episode with the initial settings of `legato_agent.py` (scenario het, random waypoint, load 2) and applies the drawn settings from the second episode on. The scenario, mobility and load in the first row (`ep` 0) of every training log are therefore not those of the network that was used. The stored input means show this: the mean backhaul rate is 0.38 Mb/s for all six models, which only het gives. The input statistics are frozen in this first episode, so they come from a network with three gateways for every model.

## Reproducing

1. Install ns-3.48 (and ns3-ai only if you want to train). Build: `NS3DIR=<ns-3 dir> code/build.sh`.
2. Evaluate a model: see `code/run_example.sh`. Each run prints one `RESULT` line.
3. Statistics and figures from the included data: `python3 analysis/paired_stats.py`, `python3 analysis/result_figures.py`, `python3 analysis/diagrams.py` (Python 3, numpy, pandas, scipy, matplotlib).

Training settings: 80 episodes (F) or 150 episodes (R) of 300 s; agent seeds 7, 8, 9 (F1-F3, simulation runs 101+, 201+, 301+) and 21, 22, 23 (R1-R3, runs 401+, 501+, 601+); network 14-32-32-1 (tanh); gamma 0.8; Adam 0.001; batch 64; buffer 100,000; warm-up 1,000; epsilon 1 to 0.05 over 40,000 steps; target update every 1,000 steps.

## Licenses

Code (`code/`, `analysis/`): GNU General Public License version 2 (GPL-2.0-only), as required for programs built on ns-3.
Data and models (`data/`, `models/`): Creative Commons Attribution 4.0 International (CC BY 4.0).
