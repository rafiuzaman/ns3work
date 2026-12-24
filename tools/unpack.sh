#!/bin/bash
# unpack.sh -- unpacks the traces into work/traces and the stored runs into work/runs/<list>/
set -eu
cd "$(dirname "$0")/.."; mkdir -p work/traces work/runs
for f in traces/*.tar.xz; do tar xJf "$f" -C work/traces; done
for f in runs/*.tgz; do tar xzf "$f" -C work/runs; done
echo "traces: $(ls work/traces | wc -l)   stored runs: $(find work/runs -name '*.out' | wc -l)"
