#!/bin/bash
# Runs the list of tools/pgo_training.txt with an instrumented BadZX, in several parts at once. Used by pgo_linux.sh and pgo_macos.sh
# Usage, from the folder of the repository: tools/pgo_train.sh <instrumented BadZX> <folder of the files of the list>

set -e

JOBS=6 # The parts of the list that run at once

program=$1
files=$2

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The longest programs first, so that the parts end at about the same time
tr -d '\r' < tools/pgo_training.txt | grep -v '^#' | grep '|' | sort -t '|' -k 2 -n -r | awk -v jobs=$JOBS -v work="$work" '{ print > (work "/" (NR % jobs) ".txt") }'

pids=()
for list in "$work"/*.txt; do
    "$program" --pgo-train "$list" "$files" &
    pids+=($!)
done

for pid in "${pids[@]}"; do
    wait "$pid" || { echo "The training failed"; exit 1; }
done
