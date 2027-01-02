#!/bin/sh
# Adds BadZX to the applications menu of the Linux desktop, which also gives it its icon in the dock. For the current user only
# Usage: ./add-to-menu.sh, again after moving the folder of BadZX, or ./add-to-menu.sh remove

folder=$(cd "$(dirname "$0")" && pwd) || exit 1
menu="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
launcher="$menu/badzx.desktop"

if [ "$1" = remove ]; then
    rm -f "$launcher" || exit 1
    echo "BadZX is no longer in the applications menu."
    exit 0
fi

if [ ! -x "$folder/BadZX" ]; then
    echo "BadZX isn't in $folder: keep this file next to it."
    exit 1
fi

# The characters with a meaning in a .desktop file: in a quoted program, and in any value
program=$(printf '%s' "$folder/BadZX" | sed 's/[\\"`$]/\\&/g; s/\\/\\\\/g; s/%/%%/g')
icon=$(printf '%s' "$folder/badzx.png" | sed 's/\\/\\\\/g')

mkdir -p "$menu" && cat > "$launcher" << END || exit 1
[Desktop Entry]
Type=Application
Name=BadZX
Comment=ZX Spectrum emulator
Exec="$program" %f
Icon=$icon
StartupWMClass=BadZX
Terminal=false
Categories=Game;Emulator;
END

echo "BadZX is in the applications menu now. If it's open, close it and open it again to see its icon."
