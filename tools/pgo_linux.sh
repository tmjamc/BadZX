#!/bin/bash
# Makes the optimized (PGO) build of Linux, with GCC: builds the instrumented BadZX, trains it and builds the final one with the profile.
# Usage, from the folder of the repository: tools/pgo_linux.sh <folder of the files of tools/pgo_training.txt>
# The result is build/linux-release-pgo-use/BadZX, ready for tools/package.sh. The training needs a few minutes and an audio device, but doesn't sound.

set -e

files=$1

if [ ! -d "$files" ]; then
    echo "Usage: tools/pgo_linux.sh <folder of the files of tools/pgo_training.txt>"
    exit 1
fi

cmake --preset linux-release-pgo-gen
cmake --build build/linux-release-pgo-gen --parallel --target BadZX

# GCC adds the counters to the ones of before, also the ones of each part of the list
rm -rf pgo/gcc
bash tools/pgo_train.sh build/linux-release-pgo-gen/BadZX "$files"

cmake --preset linux-release-pgo-use
cmake --build build/linux-release-pgo-use --clean-first --parallel --target BadZX
