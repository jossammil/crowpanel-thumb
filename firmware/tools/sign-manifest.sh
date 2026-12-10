#!/bin/sh
# Usage: sign-manifest.sh <version> <app.bin> <private-key.pem> <output manifest.txt>
# Writes the signed manifest the dial checks before installing an update.
set -eu
version=$1 image=$2 key=$3 output=$4
file=$(basename "$image")
size=$(wc -c < "$image" | tr -d ' ')
hash=$(openssl dgst -sha256 -r "$image" | cut -d' ' -f1)
body=$(mktemp "${TMPDIR:-/tmp}/manifest.XXXXXX")
trap 'rm -f "$body" "$body.sig"' EXIT HUP INT TERM
printf 'CROWPANEL-OTA 1\nversion %s\nsize %s\nsha256 %s\nfile %s\n' "$version" "$size" "$hash" "$file" > "$body"
openssl dgst -sha256 -sign "$key" -out "$body.sig" "$body"
{ cat "$body"; printf 'sig %s\n' "$(od -An -v -tx1 "$body.sig" | tr -d ' \n')"; } > "$output"
