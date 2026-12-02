#ifndef GUEST_WORKLOAD_H
#define GUEST_WORKLOAD_H

#include <pthread.h>
#include "common.h"

/* Represents an active Guest Virtual Machine running on Source Host A */
typedef struct {
    uint8_t ram[NUM_PAGES][PAGE_SIZE]; /* Guest physical RAM frames (1 MB) */
    uint8_t dirty_bitmap[NUM_PAGES];   /* 1 = modified since last scan, 0 = clean */
    vCPUState cpu;                     /* Virtual CPU register context */
    pthread_mutex_t lock;              /* Synchronizes guest writes & migrator scans */
    volatile int running;              /* 1 while guest thread is active */
    volatile int paused;               /* 1 during Stop-and-Copy freeze */
    uint64_t write_delay_us;           /* Inter-write delay (adjusted by rate limiter) */
    uint32_t pages_per_tick;           /* Number of pages dirtied per execution tick */
    uint32_t working_set_size;         /* Hot page locality window */
} GuestVM;

void vm_init(GuestVM *vm, WorkloadProfile profile);
void *guest_execution_loop(void *arg);
void vm_destroy(GuestVM *vm);

#endif /* GUEST_WORKLOAD_H */