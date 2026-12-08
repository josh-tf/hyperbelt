#!/usr/bin/env bash
# Usage: build.sh [Hyperbelt]. Builds that plugin for the Windows client and the Windows and Linux
# dedicated servers, merged into one zip, with the toolchain in
# ~/development/satisfactory/.toolchains (see that repo's scripts/build-linux.sh).
set -euo pipefail
ulimit -c 0
root=$(cd "$(dirname "$0")/.." && pwd)
plugin=${1:-Hyperbelt}
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
project="$T/sml-project/FactoryGame.uproject"
engine="$T/UnrealEngineCSS"
export WINEDEBUG=-all UE_WINE_MSVC="$T/msvc"
dest="$T/sml-project/Mods/$plugin"
rm -rf "$dest"
cp -a "$root/$plugin" "$dest"
bash "$engine/Engine/Build/BatchFiles/Linux/Build.sh" FactoryEditor Linux Development "-Project=$project" -WaitMutex -MaxParallelActions=8
if [[ -f "$root/$plugin/$plugin.uplugin" ]] && grep -q '"CanContainContent": true' "$root/$plugin/$plugin.uplugin"; then
    # Generated content: start empty every build so nothing stale is cooked.
    python3 "$root/scripts/make-model.py"
    python3 "$root/scripts/make-lift.py"
    uv run --quiet --with numpy --with pillow python "$root/scripts/make-frame.py"
    rm -rf "$dest/Content"
    mkdir -p "$dest/Content"
    "$engine/Engine/Binaries/Linux/UnrealEditor-Cmd" "$project" -run=pythonscript "-script=$root/scripts/make-assets.py" \
        -unattended -nosplash -nullrhi -DDC-ForceMemoryCache
    for asset in {Build,Desc,Recipe}_Hyper{belt,lift}Mk{1,2,3} {SM,MI}_HyperbeltMk{1,2,3} MI_Hyperbelt{Frame,Strip}Mk{1,2,3} T_HyperbeltFrame_BC_Mk{1,2,3} MI_Hyperlift{,Mid,Housing}Mk{1,2,3} SM_Hyperlift{Bottom,Mid,Top}Mk{1,2,3} Icons/Icon_Hyper{belt,lift}Mk{1,2,3} Research_HyperbeltMk{1,2,3} ResearchTree_Hyperbelt; do
        [[ -f "$dest/Content/$asset.uasset" ]] || { echo "Missing generated asset: $asset" >&2; exit 1; }
    done
fi
bash "$engine/Engine/Build/BatchFiles/RunUAT.sh" "-ScriptsForProject=$project" PackagePlugin "-project=$project" \
    -DLCName=$plugin -clientconfig=Shipping -serverconfig=Shipping -utf8output -build -nocompileeditor \
    -ubtargs=-MaxParallelActions=8 -platform=Win64 -server -serverplatform=Win64+Linux -merge
mkdir -p "$root/dist"
rm -f "$T/sml-project/Saved/ArchivedPlugins/$plugin/"*.zip.old
cp "$T/sml-project/Saved/ArchivedPlugins/$plugin/$plugin.zip" "$root/dist/"
echo "Package: $root/dist/$plugin.zip"
