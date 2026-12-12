#!/usr/bin/env bash
set -e

make clean && make
rm -f results/migration_metrics.csv

./bin/dest_daemon &
DAEMON_PID=$!
trap "kill $DAEMON_PID 2>/dev/null || true" EXIT

sleep 0.5

for PROFILE in 1 2 3; do
    ./bin/source_migrator $PROFILE
    sleep 0.4
done

printf "\n=== Exported CSV Benchmark Summary ===\n"
cat results/migration_metrics.csv
