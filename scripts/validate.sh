#!/bin/bash
set -uo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
pluginval="$root/tools/bin/pluginval.app/Contents/MacOS/pluginval"
logs="$root/build/validation"
mkdir -p "$logs"

check_auval() {
    for attempt in 1 2 3; do
        if auval -v aumu Ek01 Ektr > "$logs/auval.txt" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$logs/auval.txt"; then
            echo "auval: PASS (attempt $attempt)"
            return 0
        fi
        sleep 5
    done
    echo "auval: FAIL (see $logs/auval.txt)"
    return 1
}

check_pluginval() {
    local name
    name="$(basename "$1")"
    mkdir -p "$logs/$name"
    if "$pluginval" --strictness-level 10 --timeout-ms 600000 --output-dir "$logs/$name" --validate "$HOME/Library/Audio/Plug-Ins/$1" > "$logs/pluginval-$name.txt" 2>&1; then
        echo "pluginval $name: PASS"
    else
        echo "pluginval $name: FAIL (see $logs/pluginval-$name.txt)"
        return 1
    fi
}

status=0
jobs_running=()
check_auval & jobs_running+=($!)
check_pluginval "VST3/Ekaterina.vst3" & jobs_running+=($!)
check_pluginval "Components/Ekaterina.component" & jobs_running+=($!)
for job in "${jobs_running[@]}"; do
    wait "$job" || status=1
done
exit $status
