#!/bin/sh
set -eu
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output_dir=${1:-"$source_dir/dist"}
mkdir -p "$output_dir"
app="$output_dir/CrowPanel Thumb.app"
mkdir -p "$app/Contents/MacOS"
cp "$source_dir/Info.plist" "$app/Contents/Info.plist"
swiftc -O -swift-version 5 -target "$(uname -m)-apple-macos13.0" \
    "$source_dir"/Sources/*.swift -o "$app/Contents/MacOS/CrowPanelCompanion"
codesign --force --sign - "$app"
/usr/bin/ditto -c -k --sequesterRsrc --keepParent "$app" "$output_dir/CrowPanel Thumb Mac.zip"
