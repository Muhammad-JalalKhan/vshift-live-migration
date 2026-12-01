#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <errno.h>

#define PAGE_SIZE        4096
#define NUM_PAGES        256
#define MAX_ROUNDS       10
#define DIRTY_THRESHOLD  8
#define SERVER_IP        "127.0.0.1"
#define SERVER_PORT      9090

typedef enum {
    WORKLOAD_LOW    = 1,
    WORKLOAD_MEDIUM = 2,
    WORKLOAD_HIGH   = 3
} WorkloadProfile;

typedef enum {
    MSG_HANDSHAKE  = 1,
    MSG_ACK        = 2,
    MSG_PAGE_DATA  = 3,
    MSG_ROUND_END  = 4,
    MSG_CPU_STATE  = 5
} MessageType;

typedef struct __attribute__((packed)) {
    uint32_t msg_type;
    uint32_t round_num;
    uint32_t page_id;
    uint32_t payload_len;
    uint64_t timestamp_ns;
} PacketHeader;

typedef struct __attribute__((packed)) {
    uint64_t rip;
    uint64_t rax;
    uint64_t rbx;
    uint64_t cycles;
    uint32_t ram_checksum;
    uint32_t profile;
} vCPUState;

static inline uint32_t compute_ram_checksum(const uint8_t ram[NUM_PAGES][PAGE_SIZE]) {
    uint32_t hash = 2166136261u;
    for (int p = 0; p < NUM_PAGES; p++) {
        for (int b = 0; b < PAGE_SIZE; b++) {
            hash ^= ram[p][b];
            hash *= 16777619u;
        }
    }
    return hash;
}

static inline int send_all(int sock, const void *buf, size_t len) {
    const uint8_t *ptr = (const uint8_t *)buf;
    size_t total = 0;
    while (total < len) {
        ssize_t n = send(sock, ptr + total, len - total, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

static inline int recv_all(int sock, void *buf, size_t len) {
    uint8_t *ptr = (uint8_t *)buf;
    size_t total = 0;
    while (total < len) {
        ssize_t n = recv(sock, ptr + total, len - total, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

#endif /* COMMON_H */
