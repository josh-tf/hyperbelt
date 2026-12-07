#!/usr/bin/env bash
# Usage: build.sh [Hyperbelt|BeltSpeedTest]. Builds that plugin for the Windows client with the toolchain in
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
bash "$engine/Engine/Build/BatchFiles/RunUAT.sh" "-ScriptsForProject=$project" PackagePlugin "-project=$project" \
    -DLCName=$plugin -clientconfig=Shipping -serverconfig=Shipping -utf8output -build -nocompileeditor \
    -ubtargs=-MaxParallelActions=8 -platform=Win64
mkdir -p "$root/dist"
cp "$T/sml-project/Saved/ArchivedPlugins/$plugin/$plugin-Windows.zip" "$root/dist/"
echo "Package: $root/dist/$plugin-Windows.zip"
