#!/bin/bash
# Makes the optimized (PGO) build of Linux, with GCC: builds the instrumented BadZX, trains it and builds the final one with the profile.
# Usage, from the folder of the repository: tools/pgo_linux.sh <folder of the files of tools/pgo_training.txt>
# The result is build/linux-release-pgo-use/BadZX, ready for tools/package.sh. The training needs a few minutes and an audio device, but doesn't sound.

set -e

JOBS=6 # The parts of the list that run at once: GCC adds up their profiles

files=$1

if [ ! -d "$files" ]; then
    echo "Usage: tools/pgo_linux.sh <folder of the files of tools/pgo_training.txt>"
    exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cmake --preset linux-release-pgo-gen
cmake --build build/linux-release-pgo-gen --parallel --target BadZX

# The counters are added to the ones of before
rm -rf pgo/gcc

# The longest programs first, so that the parts end at about the same time
tr -d '\r' < tools/pgo_training.txt | grep -v '^#' | grep '|' | sort -t '|' -k 2 -n -r | awk -v jobs=$JOBS -v work="$work" '{ print > (work "/" (NR % jobs) ".txt") }'

pids=()
for list in "$work"/*.txt; do
    build/linux-release-pgo-gen/BadZX --pgo-train "$list" "$files" &
    pids+=($!)
done

for pid in "${pids[@]}"; do
    wait "$pid" || { echo "The training failed"; exit 1; }
done

cmake --preset linux-release-pgo-use
cmake --build build/linux-release-pgo-use --clean-first --parallel --target BadZX
