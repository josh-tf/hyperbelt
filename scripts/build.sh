#!/usr/bin/env bash
# Usage: build.sh [Hyperbelt]. Builds that plugin for the Windows client and the Windows and Linux
# dedicated servers, merged into one zip, with the toolchain in
# ~/development/satisfactory/.toolchains (see that repo's scripts/build-linux.sh).
set -euo pipefail
ulimit -c 0
unset HYPERBELT_SELFTEST # a release never carries the in-game checks (self-test.sh)
root=$(cd "$(dirname "$0")/.." && pwd)
plugin=${1:-Hyperbelt}
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
project="$T/sml-project/FactoryGame.uproject"
engine="$T/UnrealEngineCSS"
export WINEDEBUG=-all UE_WINE_MSVC="$T/msvc"
dest="$T/sml-project/Mods/$plugin"
rm -rf "$dest"
cp -a "$root/$plugin" "$dest"
bash "$engine/Engine/Build/BatchFiles/Linux/Build.sh" FactoryEditor Linux Development "-Project=$project" -WaitMutex -MaxParallelActions=4
if [[ -f "$root/$plugin/$plugin.uplugin" ]] && grep -q '"CanContainContent": true' "$root/$plugin/$plugin.uplugin"; then
    # Generated content: start empty every build so nothing stale is cooked.
    python3 "$root/scripts/make-model.py"
    python3 "$root/scripts/make-lift.py"
    uv run --quiet --with numpy --with pillow python "$root/scripts/make-frame.py"
    rm -rf "$dest/Content"
    mkdir -p "$dest/Content"
    "$engine/Engine/Binaries/Linux/UnrealEditor-Cmd" "$project" -run=pythonscript "-script=$root/scripts/make-assets.py" \
        -unattended -nosplash -nullrhi -DDC-ForceMemoryCache
    for asset in {Build,Desc,Recipe}_Hyper{belt,lift}Mk{1..7} {SM,MI}_HyperbeltMk{1..7} MI_Hyperbelt{Frame,Strip}Mk{1..7} T_HyperbeltFrame_BC_Mk{1..7} MI_Hyperlift{,Mid,Housing}Mk{1..7} SM_Hyperlift{Bottom,Mid,Top}Mk{1..7} Icons/Icon_Hyper{belt,lift}Mk{1..7} Research_HyperbeltMk{1..7} ResearchTree_Hyperbelt UI/T_HyperbeltUI_Plate Icons/T_HyperCategory_128; do
        [[ -f "$dest/Content/$asset.uasset" ]] || { echo "Missing generated asset: $asset" >&2; exit 1; }
    done
fi
# After the content, which starts from an empty folder.
python3 "$root/scripts/localize.py" --engine "$engine" --install "$dest"
bash "$engine/Engine/Build/BatchFiles/RunUAT.sh" "-ScriptsForProject=$project" PackagePlugin "-project=$project" \
    "-DLCName=$plugin" -clientconfig=Shipping -serverconfig=Shipping -utf8output -build -nocompileeditor \
    -ubtargs=-MaxParallelActions=4 -platform=Win64 -server -serverplatform=Win64+Linux -merge
# Release set, as Teleport Logistics ships it: combined zip (SMM and ficsit), one per platform, source, checksums.
version=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["SemVersion"])' "$root/$plugin/$plugin.uplugin")
archived="$T/sml-project/Saved/ArchivedPlugins/$plugin"
# Nor may a self-test build's leftovers get in: its log lines are UTF-16 text in the binaries.
check=$(mktemp -d)
trap 'rm -rf "$check"' EXIT
unzip -q "$archived/$plugin.zip" '*.dll' '*.so' -d "$check/binaries"
find "$check/binaries" -type f -exec strings {} + > "$check/text"
find "$check/binaries" -type f -exec strings -e l {} + >> "$check/text"
if grep -q SELFTEST "$check/text"; then
    echo "Self-test code in $archived/$plugin.zip: not a release build" >&2
    exit 1
fi
mkdir -p "$root/dist"
cd "$root/dist"
cp "$archived/$plugin.zip" "$plugin-$version.zip"
for platform in Windows WindowsServer LinuxServer; do
    cp "$archived/$plugin-$platform.zip" "$plugin-$version-$platform.zip"
done
git -C "$root" archive --format=zip --prefix="${plugin,,}-$version/" -o "$root/dist/$plugin-$version-source.zip" HEAD
sha256sum "$plugin-$version"{,-Windows,-WindowsServer,-LinuxServer,-source}.zip > SHA256SUMS
echo "Release set in $root/dist (source zip is from HEAD; tag it before releasing):"
cat SHA256SUMS
