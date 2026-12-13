#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stdint.h>
#include "common.h"

typedef struct {
    uint32_t workload_profile;
    uint32_t total_rounds;
    uint32_t total_pages_received;
    uint64_t total_bytes_received;
    double total_migration_ms;
    double service_downtime_ms;
    int checksum_verified;
} MigrationMetrics;

void telemetry_init_csv(const char *filepath);
void telemetry_log_round(uint32_t round_num, uint32_t pages_in_round, uint64_t bytes_in_round);
void telemetry_append_summary(const char *filepath, const MigrationMetrics *m);

#endif /* TELEMETRY_H */
