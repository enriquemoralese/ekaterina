#!/bin/bash
set -uo pipefail
raiz="$(cd "$(dirname "$0")/.." && pwd)"
pluginval="$raiz/tools/bin/pluginval.app/Contents/MacOS/pluginval"
registros="$raiz/build/validacion"
mkdir -p "$registros"
estado=0

auval_pasa=0
for intento in 1 2 3; do
    if auval -v aumu Ek01 Ektr > "$registros/auval.txt" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$registros/auval.txt"; then
        auval_pasa=1
        break
    fi
    sleep 5
done
if [ "$auval_pasa" = 1 ]; then
    echo "auval: PASA (intento $intento)"
else
    echo "auval: FALLA (ver $registros/auval.txt)"
    estado=1
fi

for formato in "VST3/Ekaterina.vst3" "Components/Ekaterina.component"; do
    nombre="$(basename "$formato")"
    if "$pluginval" --strictness-level 10 --timeout-ms 600000 --output-dir "$registros" --validate "$HOME/Library/Audio/Plug-Ins/$formato" > "$registros/pluginval-$nombre.txt" 2>&1; then
        echo "pluginval $nombre: PASA"
    else
        echo "pluginval $nombre: FALLA (ver $registros/pluginval-$nombre.txt)"
        estado=1
    fi
done
exit $estado
