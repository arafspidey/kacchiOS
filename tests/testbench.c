/* tests/testbench.c - Full-OS integrated host testbench for kacchiOS
 *
 * Links ALL real kernel subsystems together (memory.c, memory_test.c,
 * process.c, scheduler.c, string.c) with minimal hardware-only mocks
 * (COM1 serial output and x86 context_switch ESP tracking) to verify every
 * feature across Squad A, Squad B, and Squad C in one execution.
 */
#include "types.h"
#include "memory.h"
#include "serial.h"
#include "string.h"
#include "process.h"
#include "scheduler.h"

/* Avoid <stdio.h> so host 64-bit size_t/NULL never clashes with kernel types.h */
int printf(const char *fmt, ...);
int putchar(int c);

extern struct pcb procTable[NPROC];

/* ============================================================================
 * Minimal Hardware Mocks (Serial I/O & x86 Assembly Context Switch)
 * ============================================================================ */

static int serial_muted = 0;
static uint32_t mock_switch_calls = 0;
static uint32_t *mock_last_old_esp = NULL;
static uint32_t mock_last_new_esp = 0;

void serial_init(void) {}

void serial_putc(char c) {
    if (!serial_muted) {
        putchar(c);
    }
}

void serial_puts(const char *str) {
    if (serial_muted) {
        return;
    }
    while (*str) {
        putchar(*str++);
    }
}

char serial_getc(void) {
    return 0;
}

void context_switch(uint32_t *old_esp, uint32_t new_esp) {
    mock_switch_calls++;
    mock_last_old_esp = old_esp;
    mock_last_new_esp = new_esp;
    if (old_esp != NULL && *old_esp == 0) {
        *old_esp = 0x50000u + mock_switch_calls;
    }
}

static void task_a(void) {}
static void task_b(void) {}
static void task_c(void) {}

/* ============================================================================
 * Test Harness & Clean Subsystem Reset
 * ============================================================================ */

static int suites_run = 0;
static int suites_failed = 0;
static int checks_run = 0;
static int checks_failed = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        checks_run++;                                                        \
        if (!(cond)) {                                                       \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);              \
            checks_failed++;                                                 \
            suites_failed++;                                                 \
            return;                                                          \
        }                                                                    \
    } while (0)

static void reset_os_state(void) {
    for (int i = 0; i < NPROC; i++) {
        if (procTable[i].state != TERMINATED) {
            terminate_process(i);
        }
        procTable[i].pid = i;
        procTable[i].state = TERMINATED;
        procTable[i].name[0] = '\0';
        procTable[i].entry = NULL;
        procTable[i].stack_base = NULL;
        procTable[i].esp = 0;
        procTable[i].msg_head = 0;
        procTable[i].msg_tail = 0;
        procTable[i].msg_count = 0;
    }
    mock_switch_calls = 0;
    mock_last_old_esp = NULL;
    mock_last_new_esp = 0;
    scheduler_init();
}

/* ============================================================================
 * Suite 1: Squad A — Memory Manager Self-Test (All 16 Built-in Checks)
 * ============================================================================ */
static void suite_01_memory_selftest(void) {
    suites_run++;
    printf("[SUITE 1] Squad A: Memory manager self-test (16 checks) & pool integrity...\n");
    mem_init();

    serial_muted = 1;
    int rc = mem_selftest();
    serial_muted = 0;

    CHECK(rc == 0, "mem_selftest() must return 0 failures");

    mem_stats_t st;
    mem_get_stats(&st);
    CHECK(st.pool_bytes == 4u * 1024u * 1024u, "pool must be 4 MiB");
    CHECK(st.used_blocks == 0, "all blocks must be freed after mem_selftest");
    CHECK(st.free_blocks == 1, "pool must coalesce back to 1 free block");
    CHECK(st.free_bytes == st.largest_free, "largest_free must equal total free_bytes");

    printf("  [PASS] 16/16 memory checks passed, pool fully coalesced (%u bytes free).\n",
           (unsigned int)st.free_bytes);
}

/* ============================================================================
 * Suite 2: Squad A + B — Process Creation, Limits & Real Memory Reclamation
 * ============================================================================ */
static void suite_02_process_lifecycle_and_reclaim(void) {
    suites_run++;
    printf("[SUITE 2] Squad A+B: PCB limits, invalid inputs & real stack/heap reclamation...\n");
    reset_os_state();

    CHECK(create_null_proc() == 0, "create_null_proc() should claim PID 0");
    CHECK(create_null_proc() == -1, "duplicate create_null_proc() must fail");
    CHECK(get_state(0) == CURRENT, "PID 0 must start in CURRENT");
    CHECK(get_current() == 0, "get_current() must return 0");

    /* Validation checks */
    CHECK(create_proc("NameExceedingFifteenChars", task_a) == -1, "oversized name rejected");
    CHECK(get_state(-1) == -1 && get_state(NPROC) == -1, "get_state invalid PID rejected");
    CHECK(set_state(-1, READY) == -1 && set_state(0, 99) == -1, "set_state invalid args rejected");
    CHECK(terminate_process(-1) == -1 && terminate_process(NPROC) == -1, "terminate invalid PID");

    /* Fill remaining slots PID 1..7 */
    int pids[NPROC];
    for (int i = 1; i < NPROC; i++) {
        char name[8] = "P0";
        name[1] = (char)('0' + i);
        pids[i] = create_proc(name, task_a);
        CHECK(pids[i] == i, "create_proc should allocate sequential PID");
        CHECK(procTable[i].stack_base != NULL, "real stack_alloc must provide non-NULL stack");
        CHECK(heap_alloc((int32_t)i, 128) != NULL, "per-process heap_alloc must succeed");
    }
    CHECK(proc_count() == NPROC, "proc_count must equal NPROC (8)");
    CHECK(create_proc("Overflow", task_b) == -1, "9th process must fail when table is full");

    mem_stats_t mid;
    mem_get_stats(&mid);
    CHECK(mid.used_blocks == (uint32_t)((NPROC - 1) * 2),
          "7 stacks + 7 heap blocks must be tracked in real pool");

    /* Terminate PID 3 -> stack + heap reclaimed, then slot 3 reused cleanly */
    CHECK(terminate_process(3) == 0, "terminate PID 3");
    CHECK(terminate_process(3) == -1, "double terminate PID 3 must fail");
    CHECK(get_state(3) == TERMINATED, "PID 3 state must be TERMINATED");
    int reused = create_proc("Reused3", task_b);
    CHECK(reused == 3, "freed PCB slot 3 must be reused");

    /* Terminate all processes and confirm zero memory leaks */
    for (int i = 0; i < NPROC; i++) {
        if (get_state(i) != TERMINATED) {
            CHECK(terminate_process(i) == 0, "cleanup terminate_process");
        }
    }
    CHECK(proc_count() == 0, "proc_count must return to 0");

    mem_stats_t end;
    mem_get_stats(&end);
    CHECK(end.used_blocks == 0 && end.free_blocks == 1,
          "all stacks and heaps must be reclaimed and coalesced into 1 free block");

    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 3: Squad B — Process Utilities & BLOCKED State Transitions
 * ============================================================================ */
static void suite_03_blocked_and_utilities(void) {
    suites_run++;
    printf("[SUITE 3] Squad B: Utilities (state_name, lookup) & BLOCKED transitions...\n");
    reset_os_state();

    CHECK(strcmp(state_name(TERMINATED), "TERMINATED") == 0, "state_name TERMINATED");
    CHECK(strcmp(state_name(READY), "READY") == 0, "state_name READY");
    CHECK(strcmp(state_name(CURRENT), "CURRENT") == 0, "state_name CURRENT");
    CHECK(strcmp(state_name(BLOCKED), "BLOCKED") == 0, "state_name BLOCKED");
    CHECK(strcmp(state_name(42), "UNKNOWN") == 0, "state_name UNKNOWN");

    int p1 = create_proc("Alpha", task_a);
    int p2 = create_proc("Beta", task_b);
    CHECK(p1 >= 0 && p2 >= 0, "create_proc failed");
    CHECK(get_pid_by_name("Alpha") == p1, "lookup Alpha");
    CHECK(get_pid_by_name("Beta") == p2, "lookup Beta");
    CHECK(get_pid_by_name("Missing") == -1, "lookup missing process");

    /* Block READY process -> removed from ready queue; unblock -> restored */
    CHECK(scheduler_get_ready_count() == 2, "ready count should be 2");
    CHECK(block_process(p1) == 0, "block READY process");
    CHECK(get_state(p1) == BLOCKED, "state must be BLOCKED");
    CHECK(block_process(p1) == -1, "blocking already BLOCKED process must fail");
    CHECK(scheduler_get_ready_count() == 1, "BLOCKED process removed from ready queue");
    CHECK(unblock_process(p2) == -1, "unblocking non-BLOCKED process must fail");
    CHECK(unblock_process(p1) == 0, "unblock BLOCKED process");
    CHECK(get_state(p1) == READY, "unblocked state must be READY");
    CHECK(scheduler_get_ready_count() == 2, "unblocked process restored to ready queue");

    terminate_process(p1);
    CHECK(get_pid_by_name("Alpha") == -1, "terminated process must not match lookup");
    CHECK(block_process(p1) == -1 && unblock_process(p1) == -1, "invalid transitions on terminated");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 4: Squad B — Circular IPC Message Queues (Wrap-Around & Wakeup)
 * ============================================================================ */
static void suite_04_ipc_message_queues(void) {
    suites_run++;
    printf("[SUITE 4] Squad B: IPC circular buffer wrap-around, full/empty & wakeup...\n");
    reset_os_state();

    int rx = create_proc("Consumer", task_a);
    int tx = create_proc("Producer", task_b);
    CHECK(rx >= 0 && tx >= 0, "create_proc failed");

    int val = 0;
    CHECK(recv_msg(-1, &val) == -1 && recv_msg(rx, NULL) == -1, "invalid recv_msg args rejected");
    CHECK(send_msg(-1, 1) == -1 && msg_pending(-1) == -1, "invalid send_msg/msg_pending rejected");

    /* Fill circular queue to MSGQ_SIZE (4), verify 5th returns -2 */
    for (int i = 1; i <= MSGQ_SIZE; i++) {
        CHECK(send_msg(rx, i * 10) == 0, "send_msg within capacity");
    }
    CHECK(msg_pending(rx) == MSGQ_SIZE, "msg_pending should equal MSGQ_SIZE");
    CHECK(send_msg(rx, 999) == -2, "send_msg on full queue must return -2");

    /* Pop 2, push 2 (wrap-around), pop all 4 in strict FIFO order */
    CHECK(recv_msg(rx, &val) == 0 && val == 10, "recv 10");
    CHECK(recv_msg(rx, &val) == 0 && val == 20, "recv 20");
    CHECK(send_msg(rx, 50) == 0 && send_msg(rx, 60) == 0, "wrap-around send 50, 60");
    CHECK(recv_msg(rx, &val) == 0 && val == 30, "recv 30");
    CHECK(recv_msg(rx, &val) == 0 && val == 40, "recv 40");
    CHECK(recv_msg(rx, &val) == 0 && val == 50, "recv 50");
    CHECK(recv_msg(rx, &val) == 0 && val == 60, "recv 60");
    CHECK(msg_pending(rx) == 0, "queue should now be empty");

    /* Empty recv_msg blocks rx, then send_msg wakes rx */
    scheduler_start();
    CHECK(get_current() == rx, "Consumer starts CURRENT");
    CHECK(recv_msg(rx, &val) == 1, "empty recv_msg returns 1 and blocks");
    CHECK(get_state(rx) == BLOCKED, "Consumer state must be BLOCKED");
    yield();
    CHECK(get_current() == tx, "Producer runs after Consumer blocks");

    CHECK(send_msg(rx, 777) == 0, "Producer sends 777");
    CHECK(get_state(rx) == READY, "Consumer woken to READY");
    for (uint32_t t = 0; t < TIME_QUANTUM; t++) {
        scheduler_tick();
    }
    CHECK(get_current() == rx, "Consumer resumes");
    CHECK(recv_msg(rx, &val) == 0 && val == 777, "Consumer receives 777");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 5: Squad C — Ready Queue FIFO Ordering, Deduplication & Bounds
 * ============================================================================ */
static void suite_05_ready_queue_fifo(void) {
    suites_run++;
    printf("[SUITE 5] Squad C: Ready queue FIFO ordering, deduplication & bounds...\n");
    reset_os_state();

    int p0 = create_proc("P0", task_a);
    int p1 = create_proc("P1", task_b);
    int p2 = create_proc("P2", task_c);
    CHECK(scheduler_get_ready_count() == 3, "ready count == 3");

    enqueue(p0);
    enqueue(-1);
    enqueue(NPROC);
    dequeue(-1);
    dequeue(NPROC);
    CHECK(scheduler_get_ready_count() == 3, "duplicate/invalid enqueue/dequeue ignored");

    dequeue(p1);
    CHECK(scheduler_get_ready_count() == 2, "dequeue middle reduces count");
    enqueue(p1);
    CHECK(scheduler_get_ready_count() == 3, "re-enqueue places P1 at tail");

    scheduler_start();
    CHECK(get_current() == p0, "order 1: P0");
    for (uint32_t t = 0; t < TIME_QUANTUM; t++) scheduler_tick();
    CHECK(get_current() == p2, "order 2: P2");
    for (uint32_t t = 0; t < TIME_QUANTUM; t++) scheduler_tick();
    CHECK(get_current() == p1, "order 3: P1");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 6: Squad C (Member 5) — Null Process Idle & Immediate Preemption
 * ============================================================================ */
static void suite_06_null_process_behavior(void) {
    suites_run++;
    printf("[SUITE 6] Squad C (M5): Null process (PID 0) idle, immediate preemption & no aging...\n");
    reset_os_state();

    CHECK(create_null_proc() == 0, "create_null_proc");
    scheduler_set_null_process(0);
    scheduler_set_priority(0, PRIORITY_MIN);

    /* Idle ticks keep PID 0 CURRENT */
    for (int t = 0; t < 6; t++) {
        scheduler_tick();
        CHECK(get_current() == 0, "PID 0 stays CURRENT when no other task is READY");
    }

    /* Creating a user task triggers immediate preemption on the very next tick */
    int worker = create_proc("Worker", task_a);
    CHECK(worker == 1, "worker allocated PID 1");
    CHECK(scheduler_tick() == 1, "null process must yield on first tick when work waits");
    CHECK(get_current() == worker, "Worker preempted PID 0 immediately");

    /* Tick through multiple quanta -> null process in ready queue must NEVER age */
    for (int t = 0; t < 15; t++) {
        scheduler_tick();
    }
    struct sched_proc_info null_info;
    CHECK(scheduler_get_proc_info(0, &null_info) == 0, "get null proc info");
    CHECK(null_info.age_boosts == 0 && null_info.wait_ticks == 0,
          "null process must never accumulate aging");

    /* Terminate worker -> scheduler falls back cleanly to PID 0 */
    CHECK(terminate_process(worker) == 0, "terminate worker");
    yield();
    CHECK(get_current() == 0, "PID 0 resumes when system is idle again");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 7: Squad C — Baseline Round Robin & Context Switch Telemetry
 * ============================================================================ */
static void suite_07_baseline_round_robin(void) {
    suites_run++;
    printf("[SUITE 7] Squad C: Baseline Round Robin rotation (TIME_QUANTUM=%d)...\n", TIME_QUANTUM);
    reset_os_state();

    int a = create_proc("A", task_a);
    int b = create_proc("B", task_b);
    int c = create_proc("C", task_c);
    scheduler_start();
    CHECK(get_current() == a, "A runs first");

    for (uint32_t t = 0; t < (uint32_t)(TIME_QUANTUM * 6); t++) {
        scheduler_tick();
    }

    struct sched_proc_info ia, ib, ic;
    scheduler_get_proc_info(a, &ia);
    scheduler_get_proc_info(b, &ib);
    scheduler_get_proc_info(c, &ic);

    CHECK(ia.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "A ticks == 2 quanta");
    CHECK(ib.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "B ticks == 2 quanta");
    CHECK(ic.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "C ticks == 2 quanta");
    CHECK(scheduler_get_context_switches() == 7, "1 initial dispatch + 6 RR switches");
    CHECK(mock_switch_calls == 7, "context_switch asm invoked 7 times");
    CHECK(procTable[a].esp != 0 && procTable[b].esp != 0 && procTable[c].esp != 0,
          "all processes must have initialized/saved ESP");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 8: Squad C (Member 6) — 3-Tier Configurable Time Quantum
 * ============================================================================ */
static void suite_08_configurable_quantum(void) {
    suites_run++;
    printf("[SUITE 8] Squad C (M6): Compile-time, runtime global & per-process quantum...\n");
    reset_os_state();

    CHECK(scheduler_get_quantum() == TIME_QUANTUM, "initial global quantum == compile-time TIME_QUANTUM");
    CHECK(scheduler_set_quantum(0) == -1, "quantum 0 rejected");
    CHECK(scheduler_set_quantum(MAX_TIME_QUANTUM + 1) == -1, "quantum > MAX rejected");
    CHECK(scheduler_set_quantum(MAX_TIME_QUANTUM) == 0, "quantum == MAX accepted");
    CHECK(scheduler_set_quantum(2) == 0 && scheduler_get_quantum() == 2, "runtime quantum set to 2");

    int p0 = create_proc("Short", task_a);
    int p1 = create_proc("Long", task_b);
    CHECK(scheduler_set_proc_quantum(p1, 5) == 0, "per-process quantum override = 5");
    CHECK(scheduler_set_proc_quantum(-1, 3) == -1, "invalid PID override rejected");
    CHECK(scheduler_set_proc_quantum(p1, MAX_TIME_QUANTUM + 1) == -1, "invalid override ticks rejected");
    CHECK(scheduler_get_proc_quantum(p0) == 2, "Short inherits global quantum 2");
    CHECK(scheduler_get_proc_quantum(p1) == 5, "Long uses override quantum 5");

    scheduler_start();
    CHECK(scheduler_tick() == 0 && get_current() == p0, "Short runs tick 1/2");
    CHECK(scheduler_tick() == 1 && get_current() == p1, "Short switches after 2 ticks");

    for (int i = 0; i < 4; i++) {
        CHECK(scheduler_tick() == 0 && get_current() == p1, "Long keeps CPU during 5-tick slice");
    }
    CHECK(scheduler_tick() == 1 && get_current() == p0, "Long switches after 5 ticks");

    CHECK(scheduler_set_proc_quantum(p1, 0) == 0 && scheduler_get_proc_quantum(p1) == 2,
          "override 0 restores global quantum inheritance");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 9: Squad C (Member 6) — Priority Aging (Anti-Starvation & Ceiling)
 * ============================================================================ */
static void suite_09_priority_aging(void) {
    suites_run++;
    printf("[SUITE 9] Squad C (M6): Starvation (aging OFF) vs. Aging ON & PRIORITY_MAX clamp...\n");

    /* Part A: Aging OFF -> LowC starves */
    reset_os_state();
    CHECK(scheduler_set_aging(0) == 0 && scheduler_get_aging() == 0, "disable aging");
    CHECK(scheduler_set_quantum(2) == 0, "set quantum 2");

    int ha = create_proc("HighA", task_a);
    int hb = create_proc("HighB", task_b);
    int lc = create_proc("LowC", task_c);
    CHECK(scheduler_set_priority(ha, PRIORITY_MAX + 1) == -1, "priority > MAX rejected");
    CHECK(scheduler_set_priority(ha, PRIORITY_MIN - 1) == -1, "priority < MIN rejected");
    CHECK(scheduler_set_priority(ha, 8) == 0, "HighA prio 8");
    CHECK(scheduler_set_priority(hb, 8) == 0, "HighB prio 8");
    CHECK(scheduler_set_priority(lc, 2) == 0, "LowC prio 2");

    scheduler_start();
    for (int t = 0; t < 20; t++) scheduler_tick();
    struct sched_proc_info iha, ihb, ilc;
    scheduler_get_proc_info(ha, &iha);
    scheduler_get_proc_info(hb, &ihb);
    scheduler_get_proc_info(lc, &ilc);
    CHECK(iha.total_ticks == 10 && ihb.total_ticks == 10 && ilc.total_ticks == 0,
          "LowC must starve when aging is OFF");

    /* Part B: Aging ON -> LowC climbs and runs, then resets effective priority */
    reset_os_state();
    CHECK(scheduler_set_aging(1) == 0 && scheduler_get_aging() == 1, "enable aging");
    CHECK(scheduler_set_quantum(2) == 0, "set quantum 2");
    CHECK(scheduler_set_aging_threshold(0) == -1 && scheduler_set_aging_threshold(3) == 0,
          "aging threshold 3");
    CHECK(scheduler_set_aging_boost(0) == -1 && scheduler_set_aging_boost(PRIORITY_MAX + 1) == -1,
          "invalid aging boost rejected");
    CHECK(scheduler_set_aging_boost(2) == 0 && scheduler_get_aging_boost() == 2, "aging boost 2");

    ha = create_proc("HighA", task_a);
    hb = create_proc("HighB", task_b);
    lc = create_proc("LowC", task_c);
    scheduler_set_priority(ha, 8);
    scheduler_set_priority(hb, 8);
    scheduler_set_priority(lc, 2);

    scheduler_start();
    int lc_ran = 0, lc_switched_out = 0;
    for (int t = 0; t < 30; t++) {
        scheduler_tick();
        if (get_current() == lc) {
            lc_ran = 1;
        } else if (lc_ran) {
            lc_switched_out = 1;
            break;
        }
    }
    scheduler_get_proc_info(lc, &ilc);
    CHECK(lc_ran && lc_switched_out, "LowC must win CPU and complete its quantum");
    CHECK(ilc.age_boosts >= 3 && ilc.total_ticks == 2, "LowC boosted >= 3 times and ran 2 ticks");
    CHECK(scheduler_get_effective_priority(lc) == 2 && scheduler_get_base_priority(lc) == 2,
          "effective priority resets to base_priority on switch-out");

    /* Part C: PRIORITY_MAX ceiling clamp */
    reset_os_state();
    scheduler_set_aging(1);
    scheduler_set_aging_threshold(1);
    scheduler_set_aging_boost(5);
    int top = create_proc("Top", task_a);
    int near = create_proc("NearMax", task_b);
    scheduler_set_priority(top, PRIORITY_MAX);
    scheduler_set_priority(near, 9);
    scheduler_start();
    scheduler_apply_aging();
    CHECK(scheduler_get_effective_priority(near) == PRIORITY_MAX,
          "aging boost must clamp at PRIORITY_MAX (10)");

    reset_os_state();
    printf("  [PASS]\n");
}

/* ============================================================================
 * Suite 10: Full End-to-End Integration Stress (Squads A + B + C Combined)
 * ============================================================================ */
static void suite_10_full_system_integration(void) {
    suites_run++;
    printf("[SUITE 10] Full Integration: Memory + IPC + Null + Quantum + Aging together...\n");
    reset_os_state();

    CHECK(create_null_proc() == 0, "PID 0 null process");
    scheduler_set_null_process(0);
    scheduler_set_priority(0, PRIORITY_MIN);

    scheduler_set_quantum(2);
    scheduler_set_aging(1);
    scheduler_set_aging_threshold(2);
    scheduler_set_aging_boost(2);

    int prod = create_proc("Producer", task_a);
    int cons = create_proc("Consumer", task_b);
    int hog = create_proc("Hog", task_c);
    int low = create_proc("LowBatch", task_a);
    CHECK(prod > 0 && cons > 0 && hog > 0 && low > 0, "all 4 user procs created");

    scheduler_set_priority(prod, 7);
    scheduler_set_priority(cons, 7);
    scheduler_set_priority(hog, 9);
    scheduler_set_priority(low, 2);
    scheduler_set_proc_quantum(low, 3);

    /* Allocate dynamic heap buffers owned by user processes */
    void *pbuf = heap_alloc(prod, 256);
    void *cbuf = heap_alloc(cons, 512);
    CHECK(pbuf != NULL && cbuf != NULL, "real heap_alloc for Producer & Consumer");

    /* Wake from null process into highest-priority Hog */
    CHECK(scheduler_tick() == 1 && get_current() == hog, "Hog starts immediately");

    /* Simulate Producer blocking/waking Consumer and LowBatch aging into CPU */
    int low_ran = 0, msg = 0;
    int delivered = 0;
    for (int t = 0; t < 40; t++) {
        scheduler_tick();
        int cur = get_current();
        if (cur == cons && !delivered) {
            if (recv_msg(cons, &msg) == 1) {
                yield();
            } else {
                delivered = 1;
            }
        } else if (cur == prod && !delivered) {
            send_msg(cons, 2026);
        } else if (cur == low) {
            low_ran = 1;
        }
    }

    CHECK(delivered == 1 && msg == 2026, "IPC message 2026 delivered between running procs");
    CHECK(low_ran == 1, "LowBatch received CPU time despite Hog at priority 9");

    serial_muted = 1;
    print_proc_table();
    scheduler_print_status();
    mem_print_stats();
    serial_muted = 0;

    /* Cleanly terminate all user procs -> verify zero memory leaks */
    terminate_process(prod);
    terminate_process(cons);
    terminate_process(hog);
    terminate_process(low);
    yield();
    CHECK(get_current() == 0, "system returns to PID 0 null process");
    CHECK(proc_count() == 1, "only null process remains live");

    mem_stats_t final_mem;
    mem_get_stats(&final_mem);
    CHECK(final_mem.used_blocks == 0 && final_mem.free_blocks == 1,
          "zero leaked stack or heap blocks after full system stress test");

    reset_os_state();
    printf("  [PASS]\n");
}

int main(void) {
    printf("==================================================================\n");
    printf("  kacchiOS Unified Full-System Testbench (Squads A + B + C)\n");
    printf("  Build Config: TIME_QUANTUM=%d AGING_ENABLED=%d THRESHOLD=%d BOOST=%d\n",
           TIME_QUANTUM, AGING_ENABLED, AGING_THRESHOLD, AGING_BOOST);
    printf("==================================================================\n\n");

    suite_01_memory_selftest();
    suite_02_process_lifecycle_and_reclaim();
    suite_03_blocked_and_utilities();
    suite_04_ipc_message_queues();
    suite_05_ready_queue_fifo();
    suite_06_null_process_behavior();
    suite_07_baseline_round_robin();
    suite_08_configurable_quantum();
    suite_09_priority_aging();
    suite_10_full_system_integration();

    printf("\n==================================================================\n");
    printf("  TESTBENCH SUMMARY: %d/%d suites passed (%d/%d assertions passed)\n",
           suites_run - suites_failed, suites_run,
           checks_run - checks_failed, checks_run);
    printf("==================================================================\n");

    return (suites_failed == 0 && checks_failed == 0) ? 0 : 1;
}
