#!/bin/bash
# First install on a monochrome ZECTRIX NOTE4. Run beside draftling-note4.bin
# and SHA256SUMS. Writes immediately after checking the image and backup.
set -euo pipefail
umask 077
export NO_COLOR=1
cd "$(dirname "$0")"

stop_install() {
    echo "$*" >&2
    exit 1
}

[[ $# == 1 && $1 == /dev/cu.usbmodem?* ]] ||
    stop_install "Usage: bash flash-note4.sh /dev/cu.usbmodemXXXX"
port=$1
image=draftling-note4.bin
[[ -s $image && -f SHA256SUMS ]] || stop_install "Keep the image and SHA256SUMS beside this script."
expected=$(awk '$2 == "draftling-note4.bin" { print $1 }' SHA256SUMS)
[[ $expected =~ ^[[:xdigit:]]{64}$ ]] || stop_install "Missing or invalid image checksum."
check_image() {
    printf '%s  %s\n' "$expected" "$image" | shasum -a 256 -c - ||
        stop_install "Image checksum failed. Obtain a fresh copy of the kit."
    size=$(wc -c < "$image")
    (( size > 65536 && size <= 8388608 )) || stop_install "Unexpected merged image size."
}
check_image

if command -v esptool >/dev/null && esptool version | grep -Eq '^5\.'; then
    tool=(esptool)
elif command -v uvx >/dev/null; then
    echo "Preparing esptool 5.7.0 via uvx. First use may download it."
    uvx --from esptool==5.7.0 esptool version
    tool=(uvx --offline --from esptool==5.7.0 esptool)
else
    stop_install "Install esptool 5 or uv to flash the device."
fi
tool+=(--chip esp32s3 --port "$port" --before no-reset)

echo "Monochrome NOTE4 only. This installs Draftling without a confirmation prompt."
echo "Checking the device on $port. Keep this same device connected."
security=$("${tool[@]}" --after no-reset --no-stub get-security-info)
printf '%s\n' "$security"
grep -Fxq 'Chip ID: 9' <<< "$security" || stop_install "Expected ESP32-S3 (chip ID 9)."
grep -Fxq 'Secure Boot: Disabled' <<< "$security" &&
    grep -Fxq 'Flash Encryption: Disabled' <<< "$security" ||
    stop_install "Cannot confirm that secure boot and flash encryption are off. Stopping."

identify_note4() {
    local info mac
    info=$("${tool[@]}" --after no-reset-stub flash-id) || return 1
    printf '%s\n' "$info" >&2
    grep -Eq '^Chip type:[[:space:]]+ESP32-S3([[:space:]]|$)' <<< "$info" &&
        grep -Fxq 'Detected flash size: 16MB' <<< "$info" ||
        stop_install "Expected an ESP32-S3 with 16 MB of flash."
    mac=$(awk '$1 == "MAC:" { print $2 }' <<< "$info")
    [[ $mac =~ ^([[:xdigit:]]{2}:){5}[[:xdigit:]]{2}$ ]] ||
        stop_install "Cannot identify this device."
    printf '%s\n' "$mac"
}

# Check the original backup locally. After an install, the live flash
# will differ from that backup even though the board is the same.
valid_backup() (
    cd "$1" || return 1
    [[ -f device.txt && -f flash.bin && -f SHA256SUMS ]] || return 1
    [[ $(<device.txt) == "$device" ]] || return 1
    [[ $(wc -c < flash.bin) -eq 16777216 ]] || return 1
    local checksum
    checksum=$(shasum -a 256 flash.bin) || return 1
    [[ "$checksum" == "$(<SHA256SUMS)" ]]
)

device=$(identify_note4)
backup=
for candidate in "$HOME"/Note4-backup-*; do
    if [[ -d "$candidate" ]] && valid_backup "$candidate"; then
        backup=$candidate
        printf 'Reusing verified backup %s/flash.bin\n' "$backup"
        break
    fi
done

if [[ -z "$backup" ]]; then
    backup=$(mktemp -d "$HOME/Note4-backup-$(date +%Y%m%d-%H%M%S)-XXXXXX")
    printf 'Saving the complete 16 MiB backup in %s\n' "$backup"
    "${tool[@]}" --after no-reset-stub read-flash 0x0 0x1000000 "$backup/flash.partial"
    [[ $(wc -c < "$backup/flash.partial") -eq 16777216 ]] || stop_install "Incomplete backup."
    "${tool[@]}" --after no-reset-stub verify-flash 0x0 "$backup/flash.partial"
    (
        cd "$backup"
        mv flash.partial flash.bin
        shasum -a 256 flash.bin > SHA256SUMS
        printf '%s\n' "$device" > device.txt
    )
    printf 'Verified backup: %s/flash.bin\nKeep it private. It can contain credentials.\n' "$backup"
fi

[[ $(identify_note4) == "$device" ]] || stop_install "Device changed. Stopping."
check_image
"${tool[@]}" --after no-reset-stub write-flash 0x0 "$image"
"${tool[@]}" --after hard-reset verify-flash 0x0 "$image"
echo "Draftling verified. If the screen stays unchanged, tap RESET once."
echo "Keep your original backup in $backup"
