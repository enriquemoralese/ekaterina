#!/bin/bash
set -euo pipefail
raiz="$(cd "$(dirname "$0")/.." && pwd)"
artefactos="$raiz/build/plugin/Ekaterina_artefacts/Release"
muestras="$raiz/samples/built/piano"
destino_muestras="$HOME/Library/Application Support/Ekaterina/Muestras/piano"

cmake --build "$raiz/build" --config Release

for bundle in "$artefactos/VST3/Ekaterina.vst3" "$artefactos/AU/Ekaterina.component" "$artefactos/Standalone/Ekaterina.app"; do
    codesign --force --deep --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
done

mkdir -p "$HOME/Library/Audio/Plug-Ins/VST3" "$HOME/Library/Audio/Plug-Ins/Components"
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/Ekaterina.vst3" "$HOME/Library/Audio/Plug-Ins/Components/Ekaterina.component"
cp -R "$artefactos/VST3/Ekaterina.vst3" "$HOME/Library/Audio/Plug-Ins/VST3/"
cp -R "$artefactos/AU/Ekaterina.component" "$HOME/Library/Audio/Plug-Ins/Components/"

if [ ! -f "$muestras/mapa.json" ]; then
    echo "faltan las muestras preparadas en $muestras (corre tools/preparar_piano.py)" >&2
    exit 1
fi
mkdir -p "$destino_muestras"
rsync -a --delete "$muestras/" "$destino_muestras/"

killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "instalado: VST3, AU y muestras ($(du -sh "$destino_muestras" | cut -f1))"
