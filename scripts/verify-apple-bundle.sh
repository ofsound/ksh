#!/usr/bin/env bash
set -euo pipefail

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

expect_plist() {
    local plist=$1 key=$2 format=$3 expected=$4 actual
    actual=$(plutil -extract "$key" "$format" -o - "$plist") || fail "$plist: could not read $key ($actual)"
    [[ "$actual" == "$expected" ]] || fail "$plist: expected $key = $expected, got $actual"
}

[[ $# == 2 || $# == 3 ]] || fail "Usage: $0 {ios|iphone|macos} <KSH.app or KSH.xcarchive> [build-number], or $0 desktop <KSH_artefacts configuration directory>"
platform=$1
app=$2
repo_root=$(cd "$(dirname "$0")/.." && pwd)
version=$(<"$repo_root/VERSION")
build_number=$version
if [[ $# == 3 ]]; then
    [[ "$platform" != desktop && "$3" =~ ^[1-9][0-9]*$ ]] || fail "Expected a positive integer build number for an iOS or macOS TestFlight bundle"
    build_number=$3
fi
IFS=. read -r major minor patch <<< "$version"
au_version=$(( (major << 16) + (minor << 8) + patch ))

verify_version() {
    local plist=$1
    expect_plist "$plist" CFBundleShortVersionString raw "$version"
    expect_plist "$plist" CFBundleVersion raw "$build_number"
    printf 'Verified version %s (build %s) in %s\n' "$version" "$build_number" "$plist"
}

verify_dsym() {
    local binary=$1 symbols=$2 expected actual
    [[ -f "$symbols" ]] || fail "Missing debug symbols: $symbols"
    expected=$(xcrun dwarfdump --uuid "$binary" | awk '/^UUID:/ {print $2, $3}' | sort)
    actual=$(xcrun dwarfdump --uuid "$symbols" | awk '/^UUID:/ {print $2, $3}' | sort)
    [[ -n "$expected" && "$expected" == "$actual" ]] || fail "$symbols: UUID mismatch for $binary"
    printf 'Verified matching debug symbols for %s\n' "$binary"
}

verify_ios_sdk() {
    local plist=$1 sdk minimum=${KSH_MIN_IOS_SDK_MAJOR:-26}
    sdk=$(plutil -extract DTSDKName raw -o - "$plist") || fail "$plist: could not read DTSDKName"
    [[ "$sdk" =~ ^iphoneos([0-9]+)(\.[0-9]+)*$ ]] || fail "$plist: expected an iPhoneOS SDK, got $sdk"
    (( BASH_REMATCH[1] >= minimum )) || fail "$plist: expected iOS SDK $minimum or later, got $sdk"
    printf 'Verified %s in %s\n' "$sdk" "$plist"
}

verify_component() {
    local plist=$1 key=$2 type=$3 subtype=$4 name=$5
    verify_version "$plist"
    expect_plist "$plist" CFBundleDisplayName raw "$name"
    expect_plist "$plist" CFBundleExecutable raw "$name"
    expect_plist "$plist" "$key.name" raw "ofsound: $name"
    expect_plist "$plist" "$key.type" raw "$type"
    expect_plist "$plist" "$key.subtype" raw "$subtype"
    expect_plist "$plist" "$key.manufacturer" raw Osnd
    expect_plist "$plist" "$key.version" raw "$au_version"
}

if [[ "$platform" == desktop ]]; then
    for bundle in Standalone/KSH.app VST3/KSH.vst3 CLAP/KSH.clap; do
        verify_version "$app/$bundle/Contents/Info.plist"
    done
    verify_component "$app/AU/KSH MIDI.component/Contents/Info.plist" AudioComponents.0 aumi Ksh1 "KSH MIDI"
    instrument="$(dirname "$(dirname "$app")")/KSHInstrument_artefacts/$(basename "$app")/AU/KSH.component"
    verify_component "$instrument/Contents/Info.plist" AudioComponents.0 aumu Ksh2 KSH
    expect_plist "$app/VST3/KSH.vst3/Contents/Resources/moduleinfo.json" Version raw "$version"
    exit 0
fi

if [[ "$app" == *.xcarchive ]]; then
    app="$app/Products/Applications/KSH.app"
fi
[[ -d "$app" ]] || fail "Missing app bundle: $app"

case "$platform" in
    ios|iphone)
        families='[1,2]'
        if [[ "$platform" == iphone ]]; then
            families='[1]'
        fi
        [[ -x "$app/KSH" ]] || fail "Missing iOS app executable in $app"
        if [[ "$2" == *.xcarchive ]]; then
            verify_dsym "$app/KSH" "$2/dSYMs/KSH.app.dSYM/Contents/Resources/DWARF/KSH"
        fi
        expect_plist "$app/Info.plist" CFBundleIdentifier raw com.ofsound.ksh
        expect_plist "$app/Info.plist" ITSAppUsesNonExemptEncryption raw false
        expect_plist "$app/Info.plist" CFBundleSupportedPlatforms.0 raw iPhoneOS
        expect_plist "$app/Info.plist" UIDeviceFamily json "$families"
        expect_plist "$app/Info.plist" MinimumOSVersion raw 15.0
        verify_version "$app/Info.plist"
        verify_ios_sdk "$app/Info.plist"
        if [[ "${KSH_EXPECT_MULTICAST:-0}" == 1 ]]; then
            multicast=$(codesign -d --xml --entitlements - "$app" 2>/dev/null |
                plutil -extract 'com\.apple\.developer\.networking\.multicast' raw -o - -) ||
                fail "$app: Multicast Networking is missing from the signed entitlements"
            [[ "$multicast" == true ]] || fail "$app: expected Multicast Networking to be enabled"
            printf 'Verified signed Multicast Networking entitlement in %s\n' "$app"
        fi
        if [[ "${KSH_EXPECT_APP_GROUP:-0}" == 1 ]]; then
            for product in "$app" "$app/PlugIns/KSH.appex" "$app/PlugIns/KSH MIDI.appex"; do
                group=$(codesign -d --xml --entitlements - "$product" 2>/dev/null |
                    plutil -extract 'com\.apple\.security\.application-groups.0' raw -o - -) ||
                    fail "$product: missing signed App Group"
                [[ "$group" == group.com.ofsound.ksh ]] || fail "$product: unexpected App Group $group"
            done
        fi
        expected_manifest=ios
        manifests=("$app/PrivacyInfo.xcprivacy")
        plugins="$app/PlugIns"
        ;;
    macos)
        [[ -x "$app/Contents/MacOS/KSH" ]] || fail "Missing macOS app executable in $app"
        expect_plist "$app/Contents/Info.plist" CFBundleIdentifier raw com.ofsound.ksh
        expect_plist "$app/Contents/Info.plist" CFBundleSupportedPlatforms.0 raw MacOSX
        expect_plist "$app/Contents/Info.plist" LSMinimumSystemVersion raw 12.0
        verify_version "$app/Contents/Info.plist"
        expected_manifest=macos
        manifests=("$app/Contents/Resources/PrivacyInfo.xcprivacy")
        plugins="$app/Contents/PlugIns"
        ;;
    *) fail "Unknown platform: $platform" ;;
esac

for name in "KSH MIDI" KSH; do
    extension="$plugins/$name.appex"
    if [[ "$platform" == macos ]]; then
        plist="$extension/Contents/Info.plist"
        binary="$extension/Contents/MacOS/$name"
        manifests+=("$extension/Contents/Resources/PrivacyInfo.xcprivacy")
    else
        plist="$extension/Info.plist"
        binary="$extension/$name"
        manifests+=("$extension/PrivacyInfo.xcprivacy")
        verify_ios_sdk "$plist"
        expect_plist "$plist" MinimumOSVersion raw 15.0
        expect_plist "$plist" UIDeviceFamily json "$families"
    fi
    [[ -x "$binary" ]] || fail "Missing AUv3 executable in $extension"
    if [[ "$2" == *.xcarchive ]]; then
        verify_dsym "$binary" "$2/dSYMs/$name.appex.dSYM/Contents/Resources/DWARF/$name"
    fi
    expect_plist "$plist" NSExtension.NSExtensionPointIdentifier raw com.apple.AudioUnit-UI
    key=NSExtension.NSExtensionAttributes.AudioComponents.0
    if [[ "$name" == "KSH MIDI" ]]; then
        expect_plist "$plist" CFBundleIdentifier raw com.ofsound.ksh.kshAUv3
        verify_component "$plist" "$key" aumi Ksh1 "KSH MIDI"
    else
        expect_plist "$plist" CFBundleIdentifier raw com.ofsound.ksh.instrumentAUv3
        verify_component "$plist" "$key" aumu Ksh2 KSH
    fi
done

python3 - "$repo_root/packaging/$expected_manifest/PrivacyInfo.xcprivacy" "${manifests[@]}" <<'PY'
import plistlib
import sys
from pathlib import Path

source, *bundled_manifests = map(Path, sys.argv[1:])
expected = plistlib.loads(source.read_bytes())
for manifest in bundled_manifests:
    try:
        actual = plistlib.loads(manifest.read_bytes())
    except (OSError, ValueError) as error:
        sys.exit(f"{manifest}: {error}")
    if actual != expected:
        sys.exit(f"{manifest}: privacy declarations differ from {source}")
    print(f"Verified {manifest}")
PY
