#!/bin/bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
artefacts="$root/build/plugin/Ekaterina_artefacts/Release"
data="$HOME/Library/Application Support/Ekaterina"
sample_sets=(accurate_ms studio_tine studio_reed studio_pipe studio_strings studio_voices studio_choir studio_ensemble studio_glass
             noct_ms knight_ms choir_ooh choir_breath horns bowed_vibes vibraphone hand_chimes glockenspiel tubular_bells spaces voices)

cmake --build "$root/build" --config Release

for bundle in "$artefacts/VST3/Ekaterina.vst3" "$artefacts/AU/Ekaterina.component" "$artefacts/Standalone/Ekaterina.app"; do
    codesign --force --deep --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
done

mkdir -p "$HOME/Library/Audio/Plug-Ins/VST3" "$HOME/Library/Audio/Plug-Ins/Components"
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/Ekaterina.vst3" "$HOME/Library/Audio/Plug-Ins/Components/Ekaterina.component"
cp -R "$artefacts/VST3/Ekaterina.vst3" "$HOME/Library/Audio/Plug-Ins/VST3/"
cp -R "$artefacts/AU/Ekaterina.component" "$HOME/Library/Audio/Plug-Ins/Components/"

for set in "${sample_sets[@]}"; do
    if [ ! -f "$root/samples/built/$set/map.json" ] && [ ! -f "$root/samples/built/$set/plate.flac" ] && [ ! -f "$root/samples/built/$set/Ruby/map.json" ]; then
        echo "missing prepared samples in samples/built/$set (run tools/prepare_piano.py, tools/studio.py, tools/choir.py, tools/recorded.py or tools/vocals.py)" >&2
        exit 1
    fi
done
rm -rf "$data/Muestras"
mkdir -p "$data/Samples" "$data/Presets"
for set in "${sample_sets[@]}"; do
    rsync -a --delete "$root/samples/built/$set/" "$data/Samples/$set/"
done
for existing in "$data/Samples"/*/; do
    name="$(basename "$existing")"
    if [[ ! " ${sample_sets[*]} " =~ \ $name\  ]]; then
        rm -rf "$existing"
    fi
done
rsync -a --delete --exclude lab "$root/presets/" "$data/Presets/"

killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "installed: VST3, AU, presets and samples ($(du -sh "$data" | cut -f1))"
