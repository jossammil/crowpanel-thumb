#!/bin/sh
set -eu
firmware=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output=${1:-"$firmware/dist"}
mkdir -p "$output"
output=$(CDPATH= cd -- "$output" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/crowpanel-firmware.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
commit=15e82932c6cdde86bcf4f4de24794c906158b353
version=$(sed -n 's/^constexpr char firmwareVersion\[\] = "\([0-9.]*\)";$/\1/p' "$firmware/CrowPanelThumb/PanelState.h")
[ -n "$version" ] || { echo "firmwareVersion not found" >&2; exit 1; }
if [ -n "${CROWPANEL_DISPLAY_LIBRARY:-}" ]; then
    library=$CROWPANEL_DISPLAY_LIBRARY
else
    curl --fail --silent --show-error --location --max-time 90 \
        "https://codeload.github.com/Elecrow-RD/CrowPanel-1.46inch-HMI-ESP32-Rotary-Display/zip/$commit" -o "$work/elecrow.zip"
    unzip -q "$work/elecrow.zip" '*/example/V1.0/Arduino/RotaryScreen_1_46_Code_Core3_LVGL9/libraries/LovyanGFX/*' -d "$work/vendor"
    library=$(find "$work/vendor" -type d -name LovyanGFX -print -quit)
fi
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:USBMode=default,CDCOnBoot=default,FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB' \
    --library "$library" --build-path "$work/build" "$firmware/CrowPanelThumb"
cd "$work/build"
shasum -a 256 CrowPanelThumb.ino.bootloader.bin CrowPanelThumb.ino.partitions.bin boot_app0.bin CrowPanelThumb.ino.bin > SHA256SUMS.txt
zip -q "$output/CrowPanelThumb-$version.zip" CrowPanelThumb.ino.bootloader.bin CrowPanelThumb.ino.partitions.bin boot_app0.bin CrowPanelThumb.ino.bin flash_args SHA256SUMS.txt
cp CrowPanelThumb.ino.bin "$output/CrowPanelThumb-$version.bin"
echo "Built CrowPanel Thumb $version in $output"
