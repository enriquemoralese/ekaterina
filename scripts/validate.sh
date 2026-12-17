#!/bin/bash
set -uo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
pluginval="$root/tools/bin/pluginval.app/Contents/MacOS/pluginval"
logs="$root/build/validation"
mkdir -p "$logs"
status=0

auval_passed=0
for attempt in 1 2 3; do
    if auval -v aumu Ek01 Ektr > "$logs/auval.txt" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$logs/auval.txt"; then
        auval_passed=1
        break
    fi
    sleep 5
done
if [ "$auval_passed" = 1 ]; then
    echo "auval: PASS (attempt $attempt)"
else
    echo "auval: FAIL (see $logs/auval.txt)"
    status=1
fi

for format in "VST3/Ekaterina.vst3" "Components/Ekaterina.component"; do
    name="$(basename "$format")"
    if "$pluginval" --strictness-level 10 --timeout-ms 600000 --output-dir "$logs" --validate "$HOME/Library/Audio/Plug-Ins/$format" > "$logs/pluginval-$name.txt" 2>&1; then
        echo "pluginval $name: PASS"
    else
        echo "pluginval $name: FAIL (see $logs/pluginval-$name.txt)"
        status=1
    fi
done
exit $status
