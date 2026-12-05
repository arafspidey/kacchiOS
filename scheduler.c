/* scheduler.c - Round Robin + Configurable Time Quantum + Priority Aging */
#include "scheduler.h"
#include "process.h"
#include "serial.h"
#include "string.h"

#ifndef SCHEDULER_HOST_TEST
#include "interrupts.h"
#endif

extern struct pcb procTable[NPROC];

/* ============================================================================
 * [Member 5] Critical sections  (Shuvo Dip)
 *
 * schedule() can be entered from a process (yield, blocking) AND from the
 * timer interrupt. Interrupts are switched off while the ready queue and the
 * PCBs are being changed, so the timer can never interrupt a half-finished
 * switch. Host unit tests have no interrupts, so there it does nothing.
 * ============================================================================ */
#ifdef SCHEDULER_HOST_TEST
static uint32_t sched_lock(void) { return 0; }
static void sched_unlock(uint32_t flags) { (void)flags; }
#else
static uint32_t sched_lock(void) { return irq_disable(); }
static void sched_unlock(uint32_t flags) { irq_restore(flags); }
#endif

/* ============================================================================
 * Internal Metadata & Ready Queue State
 * ============================================================================ */

struct sched_meta {
    int initialized;
    int base_priority;
    int effective_priority;
    uint32_t wait_ticks;
    uint32_t ticks_in_quantum;
    uint32_t total_ticks;
    uint32_t times_scheduled;
    uint32_t age_boosts;
    uint32_t quantum_override;
    int in_queue;
    void (*last_entry)(void);
    void *last_stack_base;
};

static struct sched_meta meta[NPROC];
static int ready_queue[NPROC];
static int ready_count = 0;
static int current_pid = -1;
static int null_pid = -1;      /* idle process: runs only when nobody else is READY */

/* Configurable global scheduler parameters */
static uint32_t global_quantum = TIME_QUANTUM;
static int aging_enabled = AGING_ENABLED;
static uint32_t aging_threshold = AGING_THRESHOLD;
static int aging_boost = AGING_BOOST;

/* Global telemetry */
static uint32_t total_ticks = 0;
static uint32_t context_switches = 0;

/* ============================================================================
 * Internal Helpers
 * ============================================================================ */

static int valid_pid(int pid) {
    return pid >= 0 && pid < NPROC;
}

static void reset_meta_slot(int pid) {
    meta[pid].initialized = 1;
    meta[pid].base_priority = PRIORITY_DEFAULT;
    meta[pid].effective_priority = PRIORITY_DEFAULT;
    meta[pid].wait_ticks = 0;
    meta[pid].ticks_in_quantum = 0;
    meta[pid].total_ticks = 0;
    meta[pid].times_scheduled = 0;
    meta[pid].age_boosts = 0;
    meta[pid].quantum_override = 0;
    meta[pid].in_queue = 0;
    meta[pid].last_entry = procTable[pid].entry;
    meta[pid].last_stack_base = procTable[pid].stack_base;
}

/* Remove any queued PIDs that are no longer READY (e.g., terminated externally) */
static void prune_ready_queue(void) {
    int write_idx = 0;

    for (int i = 0; i < ready_count; i++) {
        int pid = ready_queue[i];
        if (valid_pid(pid) && procTable[pid].state == READY) {
            ready_queue[write_idx++] = pid;
            meta[pid].in_queue = 1;
        } else if (valid_pid(pid)) {
            meta[pid].in_queue = 0;
            if (procTable[pid].state == TERMINATED) {
                meta[pid].initialized = 0;
            }
        }
    }

    ready_count = write_idx;
}

#ifndef SCHEDULER_HOST_TEST
/* Entry wrapper for newly scheduled processes */
static void proc_trampoline(void) {
    /* A new process arrives here from context_switch() inside schedule(),
     * where interrupts were off. Switch them on, otherwise the timer could
     * never pre-empt this process. */
    __asm__ volatile ("sti");

    int pid = current_pid;
    if (pid < 0) {
        pid = get_current();
    }

    if (valid_pid(pid) && procTable[pid].entry != NULL) {
        procTable[pid].entry();
    }

    /* The process function returned: the process is finished. Interrupts
     * stay off from here on, so nothing can run on (or reuse) this stack
     * between freeing it and switching away in schedule(). */
    __asm__ volatile ("cli");
    if (valid_pid(pid)) {
        terminate_process(pid);
    }

    schedule();                         /* never returns: prev is TERMINATED */

    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}
#endif

static void print_uint(uint32_t val) {
    char buf[12];
    int i = 0;

    if (val == 0) {
        serial_putc('0');
        return;
    }

    while (val > 0) {
        buf[i++] = (char)('0' + (val % 10u));
        val /= 10u;
    }

    while (i > 0) {
        serial_putc(buf[--i]);
    }
}

static void print_padded_str(const char *s, size_t width) {
    size_t len = strlen(s);
    serial_puts(s);
    while (len < width) {
        serial_putc(' ');
        len++;
    }
}

static void print_padded_uint(uint32_t val, size_t width) {
    char buf[12];
    size_t len = 0;

    if (val == 0) {
        buf[len++] = '0';
    } else {
        while (val > 0) {
            buf[len++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }

    for (size_t i = len; i > 0; i--) {
        serial_putc(buf[i - 1]);
    }
    while (len < width) {
        serial_putc(' ');
        len++;
    }
}

/* ============================================================================
 * [Member 5] Core Scheduler & Ready Queue Implementation
 * ============================================================================ */

void scheduler_init(void) {
    ready_count = 0;
    current_pid = -1;
    null_pid = -1;
    total_ticks = 0;
    context_switches = 0;

    global_quantum = TIME_QUANTUM;
    aging_enabled = AGING_ENABLED;
    aging_threshold = AGING_THRESHOLD;
    aging_boost = AGING_BOOST;

    for (int i = 0; i < NPROC; i++) {
        ready_queue[i] = -1;
        meta[i].initialized = 0;
        meta[i].base_priority = PRIORITY_DEFAULT;
        meta[i].effective_priority = PRIORITY_DEFAULT;
        meta[i].wait_ticks = 0;
        meta[i].ticks_in_quantum = 0;
        meta[i].total_ticks = 0;
        meta[i].times_scheduled = 0;
        meta[i].age_boosts = 0;
        meta[i].quantum_override = 0;
        meta[i].in_queue = 0;
        meta[i].last_entry = NULL;
        meta[i].last_stack_base = NULL;
    }
}

void enqueue(int pid) {
    if (!valid_pid(pid)) {
        return;
    }

    /* Detect newly created process or reused PCB slot */
    if (!meta[pid].initialized ||
        procTable[pid].entry != meta[pid].last_entry ||
        procTable[pid].stack_base != meta[pid].last_stack_base) {
        if (meta[pid].in_queue) {
            dequeue(pid);
        }
        reset_meta_slot(pid);
        procTable[pid].esp = 0;
    }

    if (meta[pid].in_queue) {
        return;
    }

    if (ready_count >= NPROC) {
        prune_ready_queue();
        if (ready_count >= NPROC) {
            return;
        }
    }

    meta[pid].wait_ticks = 0;
    ready_queue[ready_count++] = pid;
    meta[pid].in_queue = 1;
}

void dequeue(int pid) {
    if (!valid_pid(pid)) {
        return;
    }

    for (int i = 0; i < ready_count; i++) {
        if (ready_queue[i] == pid) {
            for (int j = i; j < ready_count - 1; j++) {
                ready_queue[j] = ready_queue[j + 1];
            }
            ready_count--;
            ready_queue[ready_count] = -1;
            meta[pid].in_queue = 0;
            return;
        }
    }

    meta[pid].in_queue = 0;
}

void scheduler_init_stack(int pid, uint32_t stack_size) {
    if (!valid_pid(pid) || procTable[pid].stack_base == NULL) {
        return;
    }

#ifdef SCHEDULER_HOST_TEST
    (void)stack_size;
    procTable[pid].esp = 0x10000u + (uint32_t)pid * 0x1000u;
#else
    uint32_t top = (uint32_t)procTable[pid].stack_base + stack_size;
    top &= ~0x0Fu;

    uint32_t *sp = (uint32_t *)top;
    *(--sp) = (uint32_t)proc_trampoline; /* Return address popped by ret */
    *(--sp) = 0x00000002u;               /* Initial EFLAGS (bit 1 reserved) */
    *(--sp) = 0u;                        /* EBP */
    *(--sp) = 0u;                        /* EBX */
    *(--sp) = 0u;                        /* ESI */
    *(--sp) = 0u;                        /* EDI */

    procTable[pid].esp = (uint32_t)sp;
#endif
}

void scheduler_set_null_process(int pid) {
    if (valid_pid(pid)) {
        null_pid = pid;
        current_pid = pid;              /* kmain is already running as this process */
    }
}

void schedule(void) {
    uint32_t flags = sched_lock();
    prune_ready_queue();

    int prev = current_pid;
    if (prev == -1) {
        prev = get_current();
    }

    if (prev != -1 && valid_pid(prev)) {
        meta[prev].ticks_in_quantum = 0;
        meta[prev].wait_ticks = 0;
        meta[prev].effective_priority = meta[prev].base_priority;

        if (procTable[prev].state == CURRENT) {
            set_state(prev, READY);
            enqueue(prev);
        } else if (procTable[prev].state == TERMINATED) {
            meta[prev].initialized = 0;
        }
    }

    /* Select highest effective priority; strict '>' preserves FIFO Round Robin.
     * The null process is skipped: it only runs when nothing else is READY. */
    int next = -1;
    int best_prio = PRIORITY_MIN - 1;
    for (int i = 0; i < ready_count; i++) {
        int candidate = ready_queue[i];
        if (candidate == null_pid) {
            continue;
        }
        if (meta[candidate].effective_priority > best_prio) {
            best_prio = meta[candidate].effective_priority;
            next = candidate;
        }
    }

    if (next == -1 && null_pid != -1 && meta[null_pid].in_queue) {
        next = null_pid;                /* nothing else to do: go idle */
    }

    if (next == -1) {
        current_pid = -1;
        sched_unlock(flags);
        return;
    }

    dequeue(next);
    set_state(next, CURRENT);
    current_pid = next;

    meta[next].ticks_in_quantum = 0;
    meta[next].wait_ticks = 0;
    meta[next].times_scheduled++;

    if (next == prev) {
        sched_unlock(flags);
        return;
    }

    context_switches++;

    if (procTable[next].esp == 0 && procTable[next].stack_base != NULL) {
        scheduler_init_stack(next, DEFAULT_STACK_SIZE);
    }

    uint32_t *old_esp = NULL;
    if (prev != -1 && valid_pid(prev) && procTable[prev].state != TERMINATED) {
        old_esp = &procTable[prev].esp;
    }

    context_switch(old_esp, procTable[next].esp);
    /* --- `prev` continues here when it is scheduled again --- */
    sched_unlock(flags);
}

void yield(void) {
    schedule();
}

void scheduler_start(void) {
    schedule();
}

int scheduler_get_ready_count(void) {
    prune_ready_queue();
    return ready_count;
}

/* ============================================================================
 * [Member 6] Configurable Time Quantum, Priority Aging & Diagnostics
 * ============================================================================ */

int scheduler_set_quantum(uint32_t ticks) {
    if (ticks < MIN_TIME_QUANTUM || ticks > MAX_TIME_QUANTUM) {
        return -1;
    }
    global_quantum = ticks;
    return 0;
}

uint32_t scheduler_get_quantum(void) {
    return global_quantum;
}

int scheduler_set_proc_quantum(int pid, uint32_t ticks) {
    if (!valid_pid(pid) || procTable[pid].state == TERMINATED) {
        return -1;
    }
    if (ticks != 0 && (ticks < MIN_TIME_QUANTUM || ticks > MAX_TIME_QUANTUM)) {
        return -1;
    }
    if (!meta[pid].initialized) {
        reset_meta_slot(pid);
    }
    meta[pid].quantum_override = ticks;
    return 0;
}

uint32_t scheduler_get_proc_quantum(int pid) {
    if (!valid_pid(pid) || !meta[pid].initialized) {
        return global_quantum;
    }
    return (meta[pid].quantum_override != 0) ? meta[pid].quantum_override : global_quantum;
}

int scheduler_set_priority(int pid, int priority) {
    if (!valid_pid(pid) || procTable[pid].state == TERMINATED) {
        return -1;
    }
    if (priority < PRIORITY_MIN || priority > PRIORITY_MAX) {
        return -1;
    }
    if (!meta[pid].initialized) {
        reset_meta_slot(pid);
    }
    meta[pid].base_priority = priority;
    meta[pid].effective_priority = priority;
    return 0;
}

int scheduler_get_base_priority(int pid) {
    if (!valid_pid(pid) || !meta[pid].initialized) {
        return -1;
    }
    return meta[pid].base_priority;
}

int scheduler_get_effective_priority(int pid) {
    if (!valid_pid(pid) || !meta[pid].initialized) {
        return -1;
    }
    return meta[pid].effective_priority;
}

int scheduler_set_aging(int enabled) {
    aging_enabled = (enabled != 0) ? 1 : 0;
    return 0;
}

int scheduler_get_aging(void) {
    return aging_enabled;
}

int scheduler_set_aging_threshold(uint32_t ticks) {
    if (ticks == 0) {
        return -1;
    }
    aging_threshold = ticks;
    return 0;
}

uint32_t scheduler_get_aging_threshold(void) {
    return aging_threshold;
}

int scheduler_set_aging_boost(int boost) {
    if (boost < 1 || boost > PRIORITY_MAX) {
        return -1;
    }
    aging_boost = boost;
    return 0;
}

int scheduler_get_aging_boost(void) {
    return aging_boost;
}

void scheduler_apply_aging(void) {
    prune_ready_queue();

    if (!aging_enabled) {
        return;
    }

    for (int i = 0; i < ready_count; i++) {
        int pid = ready_queue[i];
        if (pid == null_pid) {
            continue;                   /* idle process never ages */
        }
        meta[pid].wait_ticks++;

        if (meta[pid].wait_ticks >= aging_threshold) {
            meta[pid].wait_ticks = 0;
            if (meta[pid].effective_priority < PRIORITY_MAX) {
                int boosted = meta[pid].effective_priority + aging_boost;
                if (boosted > PRIORITY_MAX) {
                    boosted = PRIORITY_MAX;
                }
                meta[pid].effective_priority = boosted;
                meta[pid].age_boosts++;
            }
        }
    }
}

int scheduler_tick(void) {
    total_ticks++;
    scheduler_apply_aging();

    int pid = current_pid;
    if (pid == -1) {
        pid = get_current();
    }

    /* Idle but work is waiting (e.g. a process was just created): switch now
     * instead of letting the null process use up a whole quantum. */
    if (pid != -1 && pid == null_pid && ready_count > 0) {
        schedule();
        return 1;
    }

    if (pid != -1 && valid_pid(pid) && procTable[pid].state == CURRENT) {
        meta[pid].ticks_in_quantum++;
        meta[pid].total_ticks++;

        if (meta[pid].ticks_in_quantum >= scheduler_get_proc_quantum(pid)) {
            schedule();
            return 1;
        }
    }

    return 0;
}

int scheduler_get_proc_info(int pid, struct sched_proc_info *out) {
    if (!valid_pid(pid) || out == NULL || procTable[pid].state == TERMINATED) {
        return -1;
    }
    if (!meta[pid].initialized) {
        reset_meta_slot(pid);
    }

    out->pid = pid;
    out->base_priority = meta[pid].base_priority;
    out->effective_priority = meta[pid].effective_priority;
    out->wait_ticks = meta[pid].wait_ticks;
    out->ticks_in_quantum = meta[pid].ticks_in_quantum;
    out->total_ticks = meta[pid].total_ticks;
    out->times_scheduled = meta[pid].times_scheduled;
    out->age_boosts = meta[pid].age_boosts;
    out->quantum_override = meta[pid].quantum_override;
    out->in_queue = meta[pid].in_queue;
    return 0;
}

uint32_t scheduler_get_total_ticks(void) {
    return total_ticks;
}

uint32_t scheduler_get_context_switches(void) {
    return context_switches;
}

void scheduler_print_status(void) {
    prune_ready_queue();

    serial_puts("=== Scheduler Status ===\n");
    serial_puts("Quantum: ");
    print_uint(global_quantum);
    serial_puts(" | Aging: ");
    serial_puts(aging_enabled ? "ON" : "OFF");
    serial_puts(" (threshold=");
    print_uint(aging_threshold);
    serial_puts(", boost=");
    print_uint((uint32_t)aging_boost);
    serial_puts(") | Ticks: ");
    print_uint(total_ticks);
    serial_puts(" | Switches: ");
    print_uint(context_switches);
    serial_puts("\n");

    serial_puts("PID  NAME            STATE       BASE  EFF   WAIT  QUANT  TICKS  BOOSTS\n");
    for (int i = 0; i < NPROC; i++) {
        if (procTable[i].state == TERMINATED) {
            continue;
        }

        print_padded_uint((uint32_t)i, 5);
        print_padded_str(procTable[i].name, 16);
        print_padded_str(state_name(procTable[i].state), 12);
        print_padded_uint((uint32_t)meta[i].base_priority, 6);
        print_padded_uint((uint32_t)meta[i].effective_priority, 6);
        print_padded_uint(meta[i].wait_ticks, 6);
        print_padded_uint(scheduler_get_proc_quantum(i), 7);
        print_padded_uint(meta[i].total_ticks, 7);
        print_padded_uint(meta[i].age_boosts, 6);
        serial_puts("\n");
    }
}
