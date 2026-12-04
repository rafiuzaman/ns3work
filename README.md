# DRL-GS: deep reinforcement learning based gateway selection in an integrated Internet-MANET

Code, trained models and data for the paper
"Deep Reinforcement Learning Based Gateway Selection in an Integrated Internet-MANET with Heterogeneous Backhaul Links under Fixed and Randomized Training"
by Rafi U Zaman, Khaleel Ur Rahman Khan, Gadala Suhasini, Gouri R. Patil, Sayyada Hajera Begum and Mohammed Saleem Khan
(submitted to Wireless Personal Communications). Contact: rafi.u.zaman@mjcollege.ac.in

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
| `data/tuning_tuned_wlb.csv`, `data/tuning_fbwlb_ducb.csv` | grid-search runs used to tune the baselines (simulation runs 101-103) |
| `data/training_logs/` | per-episode training logs of all ten trained models |
| `analysis/paired_stats.py` | paired statistics behind Tables 6-11 (writes `analysis/stats.json`, included) |
| `analysis/result_figures.py`, `analysis/diagrams.py` | Figures 4-7 and Figures 1-3 |

## evaluation_runs.csv

Key columns: `part` (M main comparison, A ablations, G unseen settings, S decision interval), `policy_label` (minhop, wlb, modwlb, tuned, fbwlb, ucb, F1-F3, R1-R3, abl_*), `setting` (equal, het, lossy, shift; gw2, gw4, mix, flap, n100, fast, fading, heavy; het-d1/het-d4/shift-d1/shift-d4 for part S), `mobility_label`, `load_pps`, `seed` (ns-3 RngRun 11-20). Runs with the same setting, mobility, load and seed are paired across policies.
The remaining columns are the simulator's RESULT fields: pdr (%), delayMs, gwSwitches, bhDrops, jainGw, fbSent, fbRelayed, gwCtrl, infUs (mean wall-clock time per DRL-GS decision, microseconds), share0-share3 (traffic share per gateway), and the run configuration.

## Reproducing

1. Install ns-3.48 (and ns3-ai only if you want to train). Build: `NS3DIR=<ns-3 dir> code/build.sh`.
2. Evaluate a model: see `code/run_example.sh`. Each run prints one `RESULT` line.
3. Statistics and figures from the included data: `python3 analysis/paired_stats.py`, `python3 analysis/result_figures.py`, `python3 analysis/diagrams.py` (Python 3, numpy, pandas, scipy, matplotlib).

Training settings: 80 episodes (F) or 150 episodes (R) of 300 s; agent seeds 7, 8, 9 (F1-F3, simulation runs 101+, 201+, 301+) and 21, 22, 23 (R1-R3, runs 401+, 501+, 601+); network 14-32-32-1 (tanh); gamma 0.8; Adam 0.001; batch 64; buffer 100,000; warm-up 1,000; epsilon 1 to 0.05 over 40,000 steps; target update every 1,000 steps.

## Licenses

Code (`code/`, `analysis/`): GNU General Public License version 2 (GPL-2.0-only), as required for programs built on ns-3.
Data and models (`data/`, `models/`): Creative Commons Attribution 4.0 International (CC BY 4.0).
