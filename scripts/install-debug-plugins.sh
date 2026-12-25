#!/usr/bin/env bash
# Install the local Ninja build and check the AUs selected by macOS.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Debug -DKSH_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build Builds --target KSH_AU KSHInstrument_AU KSH_VST3

version=$(<VERSION)
plugins="$HOME/Library/Audio/Plug-Ins"
products=Builds/KSH_artefacts/Debug
stage=$(mktemp -d "${TMPDIR:-/tmp}/ksh-plugins.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT

install_bundle() {
    local source=$1 name=${1##*/} directory="$plugins/$2"
    local copy="$stage/$name" destination="$directory/$name"
    ditto "$source" "$copy"
    if [[ $(plutil -extract CFBundleShortVersionString raw -o - "$copy/Contents/Info.plist") != "$version" ]]; then
        echo "Unexpected version in $source. Expected $version." >&2
        exit 1
    fi
    codesign --force --sign - "$copy"
    mkdir -p "$directory"
    rsync -ac --delete "$copy/" "$destination/"
    codesign --verify --strict "$destination"
    diff -qr "$copy" "$destination"
    touch "$destination"
    echo "Verified $destination ($version)"
}

install_bundle "Builds/KSHInstrument_artefacts/Debug/AU/KSH.component" Components
install_bundle "$products/AU/KSH MIDI.component" Components
install_bundle "$products/VST3/KSH.vst3" VST3

# AUv2 and AUv3 share IDs. A successful copy alone cannot tell us which one a host sees.
echo "KSH registrations and locations reported by macOS"
auval -al | grep -i -A1 -E 'Ksh[12].*Osnd|ofsound: KSH' || echo "No KSH entries found by auval."
status=0
auval -v aumu Ksh2 Osnd || status=1
auval -v aumi Ksh1 Osnd || status=1
exit "$status"
