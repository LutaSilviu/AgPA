#!/usr/bin/env bash
set -euo pipefail

make
mkdir -p results

ROWS="${ROWS:-4000}"
COLS="${COLS:-4000}"
GENERATIONS="${GENERATIONS:-200}"
SEED="${SEED:-42}"
PATTERN="${PATTERN:-random}"
PROCESSES="${PROCESSES:-1 2 4 8}"
CSV="${CSV:-results/strong_scaling.csv}"

echo "processes,total_time,comm_time,compute_time,speedup,efficiency" > "$CSV"

baseline=""
for processes in $PROCESSES; do
    output="results/strong_p${processes}.pgm"
    timing="$(mpirun --allow-run-as-root --oversubscribe -np "$processes" \
        ./life_mpi "$ROWS" "$COLS" "$GENERATIONS" "$SEED" "$output" "$PATTERN" | tail -n 1)"

    total_time="$(echo "$timing" | awk -F, '{print $5}')"
    comm_time="$(echo "$timing" | awk -F, '{print $6}')"
    compute_time="$(echo "$timing" | awk -F, '{print $7}')"

    if [[ -z "$baseline" ]]; then
        baseline="$total_time"
    fi

    speedup="$(awk -v base="$baseline" -v total="$total_time" 'BEGIN { printf "%.6f", base / total }')"
    efficiency="$(awk -v speedup="$speedup" -v p="$processes" 'BEGIN { printf "%.6f", speedup / p }')"

    echo "$processes,$total_time,$comm_time,$compute_time,$speedup,$efficiency" >> "$CSV"
done

echo "Wrote $CSV"
