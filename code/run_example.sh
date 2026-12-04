#!/bin/bash
# Examples (run from the ns-3.48 directory after build.sh). One run prints a RESULT line with all metrics.
# DRL-GS model R1, het scenario, random waypoint, 4 packets/s per source, evaluation seed 11:
./ns3 run "legato-iim --policy=legato --model=$PWD/../drlgs/models/R1.txt --mobility=rwp --cbrRate=4 \
  --bhRate=512kbps,128kbps,512kbps --bhDelay=20ms,80ms,20ms --bhLoss=0,0,0 --RngRun=11"
# Tuned WLB on the same configuration:
./ns3 run "legato-iim --policy=tuned --wA=0.75 --wB=0.25 --wC=0 --wD=0 --mobility=rwp --cbrRate=4 \
  --bhRate=512kbps,128kbps,512kbps --bhDelay=20ms,80ms,20ms --bhLoss=0,0,0 --RngRun=11"
# FB-WLB and D-UCB with their tuned constants:
#   --policy=fbwlb --wA=0.75 --wB=0.25 --wC=0 --wD=0 --wE=0.125 --wF=0
#   --policy=ucb --ucbGamma=0.97 --ucbC=0.2
# Training (needs ns3-ai; regime R shown):
#   python3 legato_agent.py --ns3 <ns-3 dir> --out out/R1 --episodes 150 --seed 21 --runBase 401 \
#     --randomize 0.6 --speeds 1-5,1-5,2-10,3-15
