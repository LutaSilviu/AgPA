#!/usr/bin/env bash
set -euo pipefail

make
mkdir -p results

BASE_ROWS_PER_PROCESS="${BASE_ROWS_PER_PROCESS:-1000}"
COLS="${COLS:-4000}"
GENERATIONS="${GENERATIONS:-200}"
SEED="${SEED:-42}"
PATTERN="${PATTERN:-random}"
PROCESSES="${PROCESSES:-1 2 4 8}"
CSV="${CSV:-results/weak_scaling.csv}"

echo "processes,rows,cols,total_time,comm_time,compute_time" > "$CSV"

for processes in $PROCESSES; do
    rows=$((BASE_ROWS_PER_PROCESS * processes))
    output="results/weak_p${processes}.pgm"
    timing="$(mpirun --allow-run-as-root --oversubscribe -np "$processes" \
        ./life_mpi "$rows" "$COLS" "$GENERATIONS" "$SEED" "$output" "$PATTERN" | tail -n 1)"

    total_time="$(echo "$timing" | awk -F, '{print $5}')"
    comm_time="$(echo "$timing" | awk -F, '{print $6}')"
    compute_time="$(echo "$timing" | awk -F, '{print $7}')"

    echo "$processes,$rows,$COLS,$total_time,$comm_time,$compute_time" >> "$CSV"
done

echo "Wrote $CSV"
