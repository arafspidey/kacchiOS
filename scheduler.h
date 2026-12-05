/* scheduler.h - Core Round Robin & Advanced Configurable Scheduler Interface */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "types.h"

/* ============================================================================
 * Compile-Time Configurable Defaults (override via Makefile -D flags)
 * ============================================================================ */

#ifndef TIME_QUANTUM
#define TIME_QUANTUM 4          /* Default global Round Robin time slice (ticks) */
#endif

#ifndef MIN_TIME_QUANTUM
#define MIN_TIME_QUANTUM 1
#endif

#ifndef MAX_TIME_QUANTUM
#define MAX_TIME_QUANTUM 100
#endif

/*
 * Priority scale: higher numerical value = higher scheduling priority.
 * Effective priority starts at base_priority and may climb via Aging up to
 * PRIORITY_MAX.
 */
#ifndef PRIORITY_MIN
#define PRIORITY_MIN 1
#endif

#ifndef PRIORITY_DEFAULT
#define PRIORITY_DEFAULT 5
#endif

#ifndef PRIORITY_MAX
#define PRIORITY_MAX 10
#endif

#ifndef AGING_ENABLED
#define AGING_ENABLED 1         /* 1 = enabled, 0 = disabled */
#endif

#ifndef AGING_THRESHOLD
#define AGING_THRESHOLD 5       /* Waiting ticks before one aging priority boost */
#endif

#ifndef AGING_BOOST
#define AGING_BOOST 1           /* Priority increment applied per aging step */
#endif

#ifndef DEFAULT_STACK_SIZE
#define DEFAULT_STACK_SIZE 4096 /* Stack size assumed when initializing process ESP */
#endif

/* ============================================================================
 * Scheduler Diagnostics Structure
 * ============================================================================ */

struct sched_proc_info {
    int pid;
    int base_priority;
    int effective_priority;
    uint32_t wait_ticks;
    uint32_t ticks_in_quantum;
    uint32_t total_ticks;
    uint32_t times_scheduled;
    uint32_t age_boosts;
    uint32_t quantum_override;  /* 0 = inherits global time quantum */
    int in_queue;
};

/* ============================================================================
 * [Member 5] Core Scheduler & Context Switch APIs
 * ============================================================================ */

void scheduler_init(void);
void enqueue(int pid);
void dequeue(int pid);
void scheduler_init_stack(int pid, uint32_t stack_size);
void context_switch(uint32_t *old_esp, uint32_t new_esp);
void schedule(void);
void yield(void);
void scheduler_start(void);
void scheduler_set_null_process(int pid);   /* pid that runs when nothing is READY */
int scheduler_get_ready_count(void);

/* ============================================================================
 * [Member 6] Advanced Scheduler APIs: Configurable Quantum, Aging & Metrics
 * ============================================================================ */

/* Global & per-process configurable time quantum */
int scheduler_set_quantum(uint32_t ticks);
uint32_t scheduler_get_quantum(void);
int scheduler_set_proc_quantum(int pid, uint32_t ticks);
uint32_t scheduler_get_proc_quantum(int pid);

/* Priority configuration */
int scheduler_set_priority(int pid, int priority);
int scheduler_get_base_priority(int pid);
int scheduler_get_effective_priority(int pid);

/* Priority aging (anti-starvation) controls */
int scheduler_set_aging(int enabled);
int scheduler_get_aging(void);
int scheduler_set_aging_threshold(uint32_t ticks);
uint32_t scheduler_get_aging_threshold(void);
int scheduler_set_aging_boost(int boost);
int scheduler_get_aging_boost(void);
void scheduler_apply_aging(void);

/* Timer tick driver & diagnostics */
int scheduler_tick(void);
int scheduler_get_proc_info(int pid, struct sched_proc_info *out);
uint32_t scheduler_get_total_ticks(void);
uint32_t scheduler_get_context_switches(void);
void scheduler_print_status(void);

#endif
