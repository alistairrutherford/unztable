#!/usr/bin/env bash
# Makes the release zip (PLAN.md §7, Phase 8): builds and installs with Tools/install.sh (so the
# zip holds exactly what was installed and checked), then packs the ad-hoc signed VST3, the
# Standalone, README.md and CHANGELOG.md into dist/UnzTable-<version>-macOS.zip.
#
#   Tools/release.sh              build, install, validate (pluginval), zip
#   Tools/release.sh --no-build   zip the last build (dist/build) again
#
# Any other option goes to install.sh (--juce DIR). The version is UnzTable.jucer's; the script
# stops if the built bundles say otherwise. Ad hoc signed, not notarized: on another Mac, macOS
# quarantines a downloaded bundle; the README says how to clear it.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRODUCTS="$REPO/dist/build/Builds/MacOSX/build/Release"

build=1 pass=()
for a in "$@"; do
    case "$a" in
        --no-build) build=0 ;;
        -h|--help) awk 'NR > 1 && /^#/ { sub (/^# ?/, ""); print; next } NR > 1 { exit }' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) pass+=("$a") ;;
    esac
done

say () { printf '== %s\n' "$*"; }
fail () { printf 'release.sh: %s\n' "$*" >&2; exit 1; }

version="$(sed -n 's/.*jucerFormatVersion="1" version="\([0-9.]*\)".*/\1/p' "$REPO/UnzTable.jucer" | head -1)"
[[ -n "$version" ]] || fail "no version in UnzTable.jucer"

if [[ $build == 1 ]]; then
    "$REPO/Tools/install.sh" --validate ${pass[@]+"${pass[@]}"}
fi

for b in UnzTable.vst3 UnzTable.app; do
    [[ -d "$PRODUCTS/$b" ]] || fail "no $b in $PRODUCTS: run without --no-build"
    v="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$PRODUCTS/$b/Contents/Info.plist")"
    [[ "$v" == "$version" ]] || fail "$b is version $v, UnzTable.jucer says $version: build again"
    codesign --verify --deep --strict "$PRODUCTS/$b" || fail "the signature of $b doesn't verify"
done

name="UnzTable-$version-macOS"
stage="$REPO/dist/$name"
zip="$REPO/dist/$name.zip"
rm -rf "$stage" "$zip"
mkdir -p "$stage"
ditto "$PRODUCTS/UnzTable.vst3" "$stage/UnzTable.vst3"
ditto "$PRODUCTS/UnzTable.app" "$stage/UnzTable.app"
cp "$REPO/README.md" "$REPO/CHANGELOG.md" "$stage/"
(cd "$REPO/dist" && ditto -c -k --norsrc --noextattr --noacl --keepParent "$name" "$zip")
rm -rf "$stage"

say "$zip ($(du -h "$zip" | cut -f1 | tr -d ' '))"
unzip -l "$zip" | awk 'NR > 3 && $4 ~ /^[^\/]*\/[^\/]*\/?$/ { print "   " $4 }'
shasum -a 256 "$zip" | awk '{ print "   sha256 " $1 }'
