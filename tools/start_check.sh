#!/bin/bash
# Starts BadZX several times on a Mac without anybody in front (GitHub), in full screen and in a window, and checks that it closes by itself.
# Usage: start_check.sh <BadZX> <output folder>. The folder gets two pictures of the screen and the report of --measure of each start and,
# if BadZX doesn't close, what each of its threads was doing

SHARP=1000     # Identifiers of resources.h
CRT_TV_RF=1050 # The default one. Without a graphics card, each frame takes more than a second

program=$1
output=$2
settings="$HOME/Library/Application Support/BadZX/settings.json"
failed=0

mkdir -p "$output"

# set_display <full screen> <shader>: in the settings that BadZX saved
set_display()
{
    perl -pi -e "s/(\"fullScreen\":\s*)\w+/\${1}$1/; s/(\"shaderId\":\s*)\d+/\${1}$2/" "$settings"
}

# run <name> <seconds>
run()
{
    "$program" --measure "$2" > "$output/$1.txt" 2>&1 &
    local process=$!

    if [ "$2" -ge 8 ]; then
        sleep 4
        screencapture -x "$output/$1_1.png"
        sleep $(($2 - 6))
        screencapture -x "$output/$1_2.png"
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

# The first start of a program takes longer, and it creates the settings
run first 1

set_display true $SHARP
run full_screen 9
cat "$output/full_screen.txt"

set_display false $SHARP
run window 9
cat "$output/window.txt"

set_display false $CRT_TV_RF
run window_crt 14
cat "$output/window_crt.txt"

set_display false $SHARP
for n in 1 2 3 4 5 6 7 8; do
    run "quick_$n" 1
done

cp "$settings" "$output/settings.json"

# Of the crashes, written a moment after them
sleep 5
cp "$HOME/Library/Logs/DiagnosticReports/"BadZX* "$output" 2> /dev/null

exit $failed
