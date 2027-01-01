#!/bin/bash
# Makes the profile of the optimized (PGO) build of macOS, tools/pgo_macos.profdata, on Linux x64 with Clang and its llvm-profdata. To be made again for
# each release, and committed: it only has names of functions and counters. Clang can't read the profiles of a newer version than itself, so the Clang of
# Linux can't be newer than the one of Apple.
# Usage, from the folder of the repository: tools/pgo_macos.sh <folder of the files of tools/pgo_training.txt>
# Then the preset macos-release-pgo-use, on a Mac, uses it. The training needs a few minutes and an audio device, but doesn't sound.

set -e

files=$1

if [ ! -d "$files" ]; then
    echo "Usage: tools/pgo_macos.sh <folder of the files of tools/pgo_training.txt>"
    exit 1
fi

version=$(clang -dumpversion)
profdata=$(command -v "llvm-profdata-${version%%.*}" || command -v llvm-profdata)

cmake --preset macos-pgo-gen
cmake --build build/macos-pgo-gen --parallel --target BadZX

rm -rf pgo/clang
LLVM_PROFILE_FILE="$PWD/pgo/clang/%p.profraw" bash tools/pgo_train.sh build/macos-pgo-gen/BadZX "$files"

# Without the functions that were never run, as the windows: they are optimized as in a normal build, not as code that is never used
"$profdata" merge -sparse pgo/clang/*.profraw -o tools/pgo_macos.profdata
