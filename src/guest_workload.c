#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "guest_workload.h"

static void sleep_us(uint64_t microseconds) {
    struct timespec req;
    req.tv_sec = (time_t)(microseconds / 1000000ULL);
    req.tv_nsec = (long)((microseconds % 1000000ULL) * 1000ULL);
    nanosleep(&req, NULL);
}

/* Initialize Guest RAM, vCPU registers, and workload intensity parameters */
void vm_init(GuestVM *vm, WorkloadProfile profile) {
    memset(vm, 0, sizeof(GuestVM));
    pthread_mutex_init(&vm->lock, NULL);

    vm->running = 1;
    vm->paused = 0;
    vm->cpu.rip = 0x00400000ULL;
    vm->cpu.rax = 1;
    vm->cpu.rbx = 0;
    vm->cpu.cycles = 0;
    vm->cpu.profile = (uint32_t)profile;

    /* Seed deterministic initial memory contents and mark all frames dirty for Round 0 */
    for (int p = 0; p < NUM_PAGES; p++) {
        memset(vm->ram[p], (uint8_t)(p & 0xFF), PAGE_SIZE);
        vm->dirty_bitmap[p] = 1;
    }

    if (profile == WORKLOAD_LOW) {
        vm->write_delay_us = 6000;
        vm->pages_per_tick = 1;
        vm->working_set_size = 16;
    } else if (profile == WORKLOAD_HIGH) {
        vm->write_delay_us = 250;
        vm->pages_per_tick = 24;
        vm->working_set_size = 96;
    } else {
        /* Default: WORKLOAD_MEDIUM */
        vm->write_delay_us = 1500;
        vm->pages_per_tick = 4;
        vm->working_set_size = 48;
    }
}

/* Background thread simulating active guest CPU execution and memory writes */
void *guest_execution_loop(void *arg) {
    GuestVM *vm = (GuestVM *)arg;
    unsigned int seed = 42u + vm->cpu.profile;

    while (vm->running) {
        if (vm->paused) {
            sleep_us(100);
            continue;
        }

        pthread_mutex_lock(&vm->lock);
        if (!vm->paused && vm->running) {
            for (uint32_t i = 0; i < vm->pages_per_tick; i++) {
                uint32_t page_id = (uint32_t)(rand_r(&seed) % vm->working_set_size);
                uint32_t offset = (uint32_t)(rand_r(&seed) % (PAGE_SIZE - 8));
                uint8_t val = (uint8_t)((vm->cpu.cycles + i) & 0xFF);

                /* Mutate guest memory frame and flag dirty bit */
                vm->ram[page_id][offset] = val;
                vm->ram[page_id][offset + 1] = (uint8_t)(val ^ 0x5A);
                vm->dirty_bitmap[page_id] = 1;
            }
            vm->cpu.rip += 4;
            vm->cpu.rax += vm->pages_per_tick;
            vm->cpu.rbx ^= vm->cpu.rax;
            vm->cpu.cycles++;
        }
        pthread_mutex_unlock(&vm->lock);

        sleep_us(vm->write_delay_us);
    }
    return NULL;
}

void vm_destroy(GuestVM *vm) {
    pthread_mutex_destroy(&vm->lock);
}