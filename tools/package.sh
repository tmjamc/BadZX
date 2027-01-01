#!/bin/bash
# Makes the package that the users download, from a Release build of Linux or macOS. The one of Windows is made by hand (with PGO).
# The Linux build of a release is the one of tools/pgo_linux.sh, and the one of macOS, the preset macos-release-pgo-use.
# Usage, from the folder of the repository: tools/package.sh <build folder> <output folder>. The version is the one of changelog.txt

set -e

GLIBC_MAX=2.35 # Of Ubuntu 22.04, the oldest system that the manual mentions

build=$1
output=$2
version=$(sed -n '1s/^[^v]*v\([^ ]*\).*/\1/p' changelog.txt)

if [ ! -f "$build/BadZX" ] || [ -z "$output" ] || [ -z "$version" ]; then
    echo "Usage: tools/package.sh <build folder> <output folder>"
    exit 1
fi

mkdir -p "$output"
output=$(cd "$output" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# add_documents <folder>
add_documents()
{
    cp docs/manual.html LICENSE THIRD_PARTY_LICENSES.txt "$1"
    cp -R docs/images "$1"
}

if [ "$(uname)" = Darwin ]; then
    package="BadZX-$version-macos-arm64.zip"
    contents="$work/BadZX.app/Contents"
    mkdir -p "$contents/MacOS" "$contents/Resources"

    cp "$build/BadZX" "$contents/MacOS"
    strip -x "$contents/MacOS/BadZX"
    sed "s/@VERSION@/${version%%-*}/" src/resources/Info.plist > "$contents/Info.plist"
    plutil -lint "$contents/Info.plist"
    cp src/resources/images/icon/badzx.icns "$contents/Resources"

    # The Help command opens the ones inside. The others can be read before macOS allows to start BadZX
    add_documents "$contents/Resources"
    add_documents "$work"

    # Without an Apple account. The processors of Apple don't run a program without any signature
    codesign --force --sign - "$work/BadZX.app"
    codesign --verify --strict --verbose "$work/BadZX.app"

    rm -f "$output/$package"
    (cd "$work" && zip -qry "$output/$package" .)
else
    folder="BadZX-$version-linux-x64"
    package="$folder.tar.gz"
    mkdir "$work/$folder"

    cp "$build/BadZX" "$work/$folder"
    strip "$work/$folder/BadZX"
    install -m 755 tools/add-to-menu.sh "$work/$folder"
    cp src/resources/images/icon/badzx.png "$work/$folder" # For add-to-menu.sh
    add_documents "$work/$folder"

    glibc=$(objdump -T "$work/$folder/BadZX" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)
    if [ "$(printf '%s\n' "$glibc" "GLIBC_$GLIBC_MAX" | sort -V | tail -1)" != "GLIBC_$GLIBC_MAX" ]; then
        echo "It needs $glibc, newer than $GLIBC_MAX"
        exit 1
    fi

    tar -C "$work" --owner=0 --group=0 -czf "$output/$package" "$folder"
fi

echo "$output/$package"
