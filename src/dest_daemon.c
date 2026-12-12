#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "common.h"
#include "telemetry.h"

#define CSV_PATH "results/migration_metrics.csv"

static uint8_t dest_ram[NUM_PAGES][PAGE_SIZE];

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int send_ack(int client_sock, uint32_t round_num) {
    PacketHeader ack;
    memset(&ack, 0, sizeof(ack));
    ack.msg_type = MSG_ACK;
    ack.round_num = round_num;
    ack.timestamp_ns = now_ns();
    return send_all(client_sock, &ack, sizeof(ack));
}

static void handle_client(int client_sock) {
    PacketHeader hdr;
    uint32_t round_pages = 0;
    uint64_t round_bytes = 0;
    uint32_t total_rounds = 0;
    uint32_t total_pages = 0;
    uint64_t total_bytes = 0;
    uint64_t t_mig_start = 0;
    uint64_t t_freeze_start = 0;

    memset(dest_ram, 0, sizeof(dest_ram));

    while (recv_all(client_sock, &hdr, sizeof(hdr)) == 0) {
        total_bytes += sizeof(hdr);

        if (hdr.msg_type == MSG_HANDSHAKE) {
            t_mig_start = now_ns();
            printf("\n[Dest] Incoming migration handshake. Reserved %d KB target RAM.\n",
                   (NUM_PAGES * PAGE_SIZE) / 1024);
            if (send_ack(client_sock, 0) < 0) {
                fprintf(stderr, "[Dest] Failed to send handshake ACK\n");
                break;
            }
            fflush(stdout);

        } else if (hdr.msg_type == MSG_PAGE_DATA) {
            if (hdr.round_num == 99 && t_freeze_start == 0) {
                t_freeze_start = now_ns();
            }
            if (hdr.page_id >= (uint32_t)NUM_PAGES || hdr.payload_len != (uint32_t)PAGE_SIZE) {
                fprintf(stderr, "[Dest] Invalid page packet (id=%u, len=%u)\n",
                        hdr.page_id, hdr.payload_len);
                break;
            }
            if (recv_all(client_sock, dest_ram[hdr.page_id], PAGE_SIZE) < 0) {
                fprintf(stderr, "[Dest] Failed to receive page %u\n", hdr.page_id);
                break;
            }
            round_pages++;
            round_bytes += PAGE_SIZE;
            total_pages++;
            total_bytes += PAGE_SIZE;

        } else if (hdr.msg_type == MSG_ROUND_END) {
            telemetry_log_round(hdr.round_num, round_pages, round_bytes);
            total_rounds = hdr.round_num + 1;
            round_pages = 0;
            round_bytes = 0;
            fflush(stdout);

        } else if (hdr.msg_type == MSG_CPU_STATE) {
            if (t_freeze_start == 0) {
                t_freeze_start = now_ns();
            }
            if (round_pages > 0) {
                telemetry_log_round(99, round_pages, round_bytes);
            }
            if (hdr.payload_len != (uint32_t)sizeof(vCPUState)) {
                fprintf(stderr, "[Dest] Invalid vCPUState payload length (%u)\n", hdr.payload_len);
                break;
            }

            vCPUState cpu;
            if (recv_all(client_sock, &cpu, sizeof(cpu)) < 0) {
                fprintf(stderr, "[Dest] Failed to receive vCPUState\n");
                break;
            }
            total_bytes += sizeof(cpu);

            uint32_t local_checksum = compute_ram_checksum(dest_ram);
            int match = (local_checksum == cpu.ram_checksum);

            if (match) {
                send_ack(client_sock, hdr.round_num);
            }

            uint64_t t_mig_end = now_ns();
            double total_ms = (double)(t_mig_end - t_mig_start) / 1e6;
            double downtime_ms = (double)(t_mig_end - t_freeze_start) / 1e6;

            printf("[Dest] Checksum Verification: Source=0x%08X | Dest=0x%08X -> [%s]\n",
                   cpu.ram_checksum, local_checksum, match ? "MATCH" : "MISMATCH");
            printf("[Dest] vCPU Activated: RIP=0x%" PRIx64 " RAX=%" PRIu64 " RBX=%" PRIu64 " Cycles=%" PRIu64 "\n",
                   cpu.rip, cpu.rax, cpu.rbx, cpu.cycles);
            printf("[Dest] Migration Complete | Total: %.3f ms | Downtime: %.3f ms | Pages: %u\n",
                   total_ms, downtime_ms, total_pages);

            MigrationMetrics m;
            m.workload_profile = cpu.profile;
            m.total_rounds = total_rounds;
            m.total_pages_received = total_pages;
            m.total_bytes_received = total_bytes;
            m.total_migration_ms = total_ms;
            m.service_downtime_ms = downtime_ms;
            m.checksum_verified = match;
            telemetry_append_summary(CSV_PATH, &m);

            fflush(stdout);
            break;
        }
    }
}

int main(void) {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(SERVER_PORT);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("==================================================\n");
    printf(" V-SHIFT Destination Host B | Listening on 0.0.0.0:%d\n", SERVER_PORT);
    printf("==================================================\n");
    fflush(stdout);

    while (1) {
        int client_sock = accept(server_fd, NULL, NULL);
        if (client_sock < 0) {
            perror("accept");
            continue;
        }
        handle_client(client_sock);
        close(client_sock);
    }

    close(server_fd);
    return EXIT_SUCCESS;
}
