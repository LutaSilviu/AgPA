#!/usr/bin/env bash
set -euo pipefail

make
mkdir -p results

run_case() {
    local name="$1"
    local rows="$2"
    local cols="$3"
    local generations="$4"
    local seed="$5"
    local processes="$6"
    local pattern="$7"

    local serial_output="results/${name}_serial.pgm"
    local mpi_output="results/${name}_mpi.pgm"

    ./life_serial "$rows" "$cols" "$generations" "$seed" "$serial_output" "$pattern" >/dev/null
    mpirun --allow-run-as-root --oversubscribe -np "$processes" \
        ./life_mpi "$rows" "$cols" "$generations" "$seed" "$mpi_output" "$pattern" >/dev/null

    cmp "$serial_output" "$mpi_output"
}

run_case "random_np1" 64 64 50 42 1 random
run_case "glider_np2" 65 67 80 42 2 glider
run_case "blinker_np4" 71 73 60 42 4 blinker
run_case "uneven_np4" 103 97 40 12345 4 random

echo "PASS"
