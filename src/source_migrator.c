#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include "common.h"
#include "guest_workload.h"

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int send_packet(int sock, uint32_t msg_type, uint32_t round_num,
                       uint32_t page_id, const void *payload, uint32_t payload_len) {
    PacketHeader hdr;
    hdr.msg_type = msg_type;
    hdr.round_num = round_num;
    hdr.page_id = page_id;
    hdr.payload_len = payload_len;
    hdr.timestamp_ns = now_ns();

    if (send_all(sock, &hdr, sizeof(hdr)) < 0) return -1;
    if (payload_len > 0 && payload != NULL) {
        if (send_all(sock, payload, payload_len) < 0) return -1;
    }
    return 0;
}

int main(int argc, char *argv[]) {
    WorkloadProfile profile = WORKLOAD_MEDIUM;
    if (argc >= 2) {
        int p = atoi(argv[1]);
        if (p == 1) profile = WORKLOAD_LOW;
        else if (p == 2) profile = WORKLOAD_MEDIUM;
        else if (p == 3) profile = WORKLOAD_HIGH;
        else {
            fprintf(stderr, "Usage: %s [1=LOW | 2=MEDIUM | 3=HIGH]\n", argv[0]);
            return EXIT_FAILURE;
        }
    }

    const char *profile_name = (profile == WORKLOAD_LOW) ? "LOW (Idle)" :
                               (profile == WORKLOAD_HIGH) ? "HIGH (Diabolical)" : "MEDIUM (Standard)";

    printf("=================================================================\n");
    printf(" V-SHIFT Source Hypervisor | Pre-Copy Live VM Migration Engine\n");
    printf(" Workload Profile: %s | Guest RAM: %d KB (%d pages)\n",
           profile_name, (NUM_PAGES * PAGE_SIZE) / 1024, NUM_PAGES);
    printf("=================================================================\n");

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(SERVER_PORT);
    inet_pton(AF_INET, SERVER_IP, &serv_addr.sin_addr);

    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect (ensure dest_daemon is running on port 9090)");
        close(sock);
        return EXIT_FAILURE;
    }

    /* Stage 1: Reservation Handshake */
    printf("[Stage 1] Sending MSG_HANDSHAKE to target host %s:%d...\n", SERVER_IP, SERVER_PORT);
    if (send_packet(sock, MSG_HANDSHAKE, 0, 0, NULL, 0) < 0) {
        fprintf(stderr, "Failed to send handshake\n");
        close(sock);
        return EXIT_FAILURE;
    }
    PacketHeader ack_hdr;
    if (recv_all(sock, &ack_hdr, sizeof(ack_hdr)) < 0 || ack_hdr.msg_type != MSG_ACK) {
        fprintf(stderr, "Invalid handshake ACK from destination\n");
        close(sock);
        return EXIT_FAILURE;
    }
    printf("[Stage 1] Target memory reserved (MSG_ACK received).\n");

    GuestVM vm;
    vm_init(&vm, profile);
    pthread_t guest_tid;
    pthread_create(&guest_tid, NULL, guest_execution_loop, &vm);

    uint64_t t_migration_start = now_ns();
    uint64_t total_bytes_sent = sizeof(PacketHeader);
    uint32_t total_rounds = 0;

    /* Stage 2: Round 0 Bulk Transfer (all 256 pages while guest runs) */
    uint8_t page_buf[PAGE_SIZE];
    pthread_mutex_lock(&vm.lock);
    memset(vm.dirty_bitmap, 0, NUM_PAGES);
    pthread_mutex_unlock(&vm.lock);

    for (uint32_t p = 0; p < NUM_PAGES; p++) {
        pthread_mutex_lock(&vm.lock);
        memcpy(page_buf, vm.ram[p], PAGE_SIZE);
        pthread_mutex_unlock(&vm.lock);

        if (send_packet(sock, MSG_PAGE_DATA, 0, p, page_buf, PAGE_SIZE) < 0) {
            fprintf(stderr, "Socket error during Round 0\n");
            vm.running = 0;
            pthread_join(guest_tid, NULL);
            vm_destroy(&vm);
            close(sock);
            return EXIT_FAILURE;
        }
        total_bytes_sent += sizeof(PacketHeader) + PAGE_SIZE;
    }
    send_packet(sock, MSG_ROUND_END, 0, NUM_PAGES, NULL, 0);
    total_bytes_sent += sizeof(PacketHeader);
    printf("[Stage 2] Round 0 (Bulk Push): Sent %d pages (1024 KB)\n", NUM_PAGES);

    /* Stage 3: Iterative Dirty-Page Rounds + Adaptive WWS Extension */
    uint8_t snapshot[NUM_PAGES];
    uint32_t prev_dirty = NUM_PAGES;
    int stall_strikes = 0;

    for (uint32_t round = 1; round <= MAX_ROUNDS; round++) {
        /* Atomically snapshot and reset dirty bitmap */
        pthread_mutex_lock(&vm.lock);
        memcpy(snapshot, vm.dirty_bitmap, NUM_PAGES);
        memset(vm.dirty_bitmap, 0, NUM_PAGES);
        pthread_mutex_unlock(&vm.lock);

        uint32_t dirty_count = 0;
        for (int p = 0; p < NUM_PAGES; p++) {
            if (snapshot[p]) dirty_count++;
        }

        printf("[Stage 3] Round %u: %u dirty pages detected", round, dirty_count);

        /* Primary convergence condition */
        if (dirty_count <= DIRTY_THRESHOLD) {
            printf(" -> Below threshold (%d). Entering Stop-and-Copy!\n", DIRTY_THRESHOLD);
            pthread_mutex_lock(&vm.lock);
            for (int p = 0; p < NUM_PAGES; p++) {
                if (snapshot[p]) vm.dirty_bitmap[p] = 1;
            }
            pthread_mutex_unlock(&vm.lock);
            break;
        }

        /* Extension: Writable Working Set (WWS) Stall Detection & Throttling */
        if (round > 1 && dirty_count >= prev_dirty) {
            stall_strikes++;
            if (stall_strikes == 1) {
                vm.write_delay_us *= 2;
                printf(" [Extension: Throttling guest write rate -> %" PRIu64 " us]", vm.write_delay_us);
            } else {
                printf(" -> [Extension: WWS stall confirmed. Aborting pre-copy early!]\n");
                pthread_mutex_lock(&vm.lock);
                for (int p = 0; p < NUM_PAGES; p++) {
                    if (snapshot[p]) vm.dirty_bitmap[p] = 1;
                }
                pthread_mutex_unlock(&vm.lock);
                break;
            }
        } else {
            stall_strikes = 0;
        }
        printf("\n");

        for (uint32_t p = 0; p < NUM_PAGES; p++) {
            if (snapshot[p]) {
                pthread_mutex_lock(&vm.lock);
                memcpy(page_buf, vm.ram[p], PAGE_SIZE);
                pthread_mutex_unlock(&vm.lock);

                send_packet(sock, MSG_PAGE_DATA, round, p, page_buf, PAGE_SIZE);
                total_bytes_sent += sizeof(PacketHeader) + PAGE_SIZE;
            }
        }
        send_packet(sock, MSG_ROUND_END, round, dirty_count, NULL, 0);
        total_bytes_sent += sizeof(PacketHeader);

        prev_dirty = dirty_count;
        total_rounds = round;
    }

    /* Stage 4 & 5: Stop-and-Copy Freeze & vCPU State Transfer */
    uint64_t t_freeze_start = now_ns();
    pthread_mutex_lock(&vm.lock);
    vm.paused = 1;

    uint32_t final_dirty = 0;
    for (uint32_t p = 0; p < NUM_PAGES; p++) {
        if (vm.dirty_bitmap[p]) {
            send_packet(sock, MSG_PAGE_DATA, 99, p, vm.ram[p], PAGE_SIZE);
            total_bytes_sent += sizeof(PacketHeader) + PAGE_SIZE;
            final_dirty++;
        }
    }

    vm.cpu.ram_checksum = compute_ram_checksum(vm.ram);
    vCPUState final_cpu = vm.cpu;
    pthread_mutex_unlock(&vm.lock);

    send_packet(sock, MSG_CPU_STATE, 99, final_dirty, &final_cpu, sizeof(vCPUState));
    total_bytes_sent += sizeof(PacketHeader) + sizeof(vCPUState);

    /* Stage 6: Wait for Target Commitment ACK */
    if (recv_all(sock, &ack_hdr, sizeof(ack_hdr)) < 0 || ack_hdr.msg_type != MSG_ACK) {
        fprintf(stderr, "Target failed commitment verification!\n");
    }
    uint64_t t_freeze_end = now_ns();

    double total_time_ms = (double)(t_freeze_end - t_migration_start) / 1e6;
    double downtime_ms = (double)(t_freeze_end - t_freeze_start) / 1e6;

    printf("-----------------------------------------------------------------\n");
    printf("[Stage 4-6] Stop-and-Copy Complete | Final Dirty Pages: %u\n", final_dirty);
    printf("  * Total Pre-Copy Rounds : %u (+ Round 0 bulk)\n", total_rounds);
    printf("  * Total Data Transferred: %.2f KB (%" PRIu64 " bytes)\n",
           (double)total_bytes_sent / 1024.0, total_bytes_sent);
    printf("  * Total Migration Time  : %.3f ms\n", total_time_ms);
    printf("  * Service Downtime      : %.3f ms\n", downtime_ms);
    printf("  * Guest Cycles Executed : %" PRIu64 " | Final Checksum: 0x%08X\n",
           final_cpu.cycles, final_cpu.ram_checksum);
    printf("=================================================================\n");

    vm.running = 0;
    pthread_join(guest_tid, NULL);
    vm_destroy(&vm);
    close(sock);
    return EXIT_SUCCESS;
}