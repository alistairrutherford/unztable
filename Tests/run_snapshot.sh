#!/usr/bin/env bash
# The editor snapshot test (PLAN.md §8): builds Tests/Snapshot (a console app with the
# processor and editor), renders the editor and compares it with Tests/fixtures/snapshot, and
# checks that every parameter has a control and that state restores.
#
#   Tests/run_snapshot.sh            # compare
#   Tests/run_snapshot.sh --update   # write new reference images (after a deliberate UI change)
#   Tests/run_snapshot.sh --readme   # also copy the README's picture to docs/screenshot.png
#
# The images of each run are in Tests/build/snapshot.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJUCER="${PROJUCER:-$HOME/Development/JUCE/extras/Projucer/Builds/MacOSX/build/Release/Projucer.app/Contents/MacOS/Projucer}"

"$PROJUCER" --resave "$HERE/Snapshot/UnzTableSnapshot.jucer" > /dev/null
set -o pipefail
xcodebuild -project "$HERE/Snapshot/Builds/MacOSX/UnzTableSnapshot.xcodeproj" -configuration Release build 2>&1 \
    | grep -E "error:|BUILD (SUCCEEDED|FAILED)" | sort -u

cd "$HERE"
README=0
ARGS=()
for a in "$@"; do
    if [ "$a" = "--readme" ]; then README=1; else ARGS+=("$a"); fi
done
"$HERE/Snapshot/Builds/MacOSX/build/Release/UnzTableSnapshot" fixtures/snapshot build/snapshot ${ARGS[@]+"${ARGS[@]}"}
if [ "$README" = 1 ]; then
    mkdir -p "$HERE/../docs"
    cp "$HERE/build/snapshot/readme.png" "$HERE/../docs/screenshot.png"
    echo "README picture: docs/screenshot.png"
fi
