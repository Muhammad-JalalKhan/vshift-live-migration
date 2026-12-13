# V-SHIFT: Pre-Copy Live VM Migration Engine (CS-330 Topic 20)

**Course:** CS-330 Operating Systems (BS Artificial Intelligence, NUST NBC)
**Team (Group 8):**
* **Muhammad Jalal (Track A Lead):** Shared wire protocol (`include/common.h`), `Makefile`, concurrent guest workload simulator (`src/guest_workload.c`), iterative pre-copy controller & adaptive WWS throttling extension (`src/source_migrator.c`).
* **Ali Murad (Track B Lead):** Destination Host TCP server & RAM reconstruction (`src/dest_daemon.c`), high-resolution telemetry & CSV exporter (`include/telemetry.h`, `src/telemetry.c`), and automated benchmark runner (`scripts/run_benchmarks.sh`).

## Build Instructions (Ubuntu / WSL2, No Root Required)

    make clean && make

This compiles `bin/source_migrator` and `bin/dest_daemon` using `gcc -Wall -Wextra -O2 -Iinclude -pthread`.

## How to Run

### Option 1: Automated 3-Workload Benchmark Suite

    ./scripts/run_benchmarks.sh

### Option 2: Manual Side-by-Side Live Demo (Two Terminals)
* **Terminal 2 (Destination Host B — start first):** `./bin/dest_daemon`
* **Terminal 1 (Source Host A):** `./bin/source_migrator 1` (LOW), `2` (MEDIUM), or `3` (HIGH)

## Sample Output (`results/migration_metrics.csv`)

    Workload_Profile,PreCopy_Rounds,Pages_Transferred,Total_KB,Migration_Time_ms,Downtime_ms,Checksum_OK
    LOW,1,257,1034.13,48.292,1.802,PASS
    MEDIUM,1,260,1046.20,46.498,2.449,PASS
    HIGH,6,547,2201.05,53.382,1.786,PASS
