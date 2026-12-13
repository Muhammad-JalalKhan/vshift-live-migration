#include <stdio.h>
#include <sys/stat.h>
#include "telemetry.h"

void telemetry_init_csv(const char *filepath) {
    struct stat st;
    if (stat(filepath, &st) != 0) {
        FILE *fp = fopen(filepath, "w");
        if (fp) {
            fprintf(fp, "Workload_Profile,PreCopy_Rounds,Pages_Transferred,Total_KB,Migration_Time_ms,Downtime_ms,Checksum_OK\n");
            fclose(fp);
        }
    }
}

void telemetry_log_round(uint32_t round_num, uint32_t pages_in_round, uint64_t bytes_in_round) {
    printf(" [Telemetry] Round %2u | Frames Received: %3u | Payload: %7.2f KB\n",
           round_num, pages_in_round, (double)bytes_in_round / 1024.0);
}

void telemetry_append_summary(const char *filepath, const MigrationMetrics *m) {
    telemetry_init_csv(filepath);
    FILE *fp = fopen(filepath, "a");
    if (!fp) {
        perror("fopen results CSV");
        return;
    }

    const char *label = (m->workload_profile == WORKLOAD_LOW)  ? "LOW"  :
                        (m->workload_profile == WORKLOAD_HIGH) ? "HIGH" : "MEDIUM";

    fprintf(fp, "%s,%u,%u,%.2f,%.3f,%.3f,%s\n",
            label, m->total_rounds, m->total_pages_received,
            (double)m->total_bytes_received / 1024.0,
            m->total_migration_ms, m->service_downtime_ms,
            m->checksum_verified ? "PASS" : "FAIL");
    fclose(fp);
}
