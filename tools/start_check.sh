#!/bin/bash
# Starts BadZX several times on a Mac without anybody in front (GitHub), in full screen and in a window, and checks that it closes by itself.
# Usage: start_check.sh <BadZX> <output folder>. The folder gets a picture of the screen, the report of --measure and, if BadZX
# doesn't close, what each of its threads was doing

program=$1
output=$2
settings="$HOME/Library/Application Support/BadZX/settings.json"
failed=0

mkdir -p "$output"

# run <name> <seconds>
run()
{
    "$program" --measure "$2" > "$output/$1.txt" 2>&1 &
    local process=$!

    if [ "$2" -ge 5 ]; then
        sleep $(($2 - 2))
        screencapture -x "$output/$1.png"
    fi

    for ((i = 0; i < 60; i++)); do
        kill -0 $process 2> /dev/null || break
        sleep 0.5
    done

    if kill -0 $process 2> /dev/null; then
        sample $process 2 -file "$output/$1-threads.txt" > /dev/null 2>&1
        kill -9 $process
    fi

    wait $process
    local code=$?
    echo "$1: exit code $code"
    if [ $code -ne 0 ]; then
        failed=1
    fi
}

run full_screen 10
cat "$output/full_screen.txt"

if [ -f "$settings" ]; then
    cp "$settings" "$output/settings.json"
    sed -i '' -E 's/("fullScreen":[[:space:]]*)true/\1false/' "$settings"
fi

run window 10
cat "$output/window.txt"

for n in 1 2 3 4 5 6 7 8; do
    run "quick_$n" 1
done

# Of the crashes, written a moment after them
sleep 5
cp "$HOME/Library/Logs/DiagnosticReports/"BadZX* "$output" 2> /dev/null

exit $failed
