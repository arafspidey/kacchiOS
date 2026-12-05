/* tests/test_scheduler.c - Host unit tests for kacchiOS scheduler & aging */
#include "types.h"
#include "memory.h"
#include "serial.h"
#include "process.h"
#include "scheduler.h"

/* Avoid <stdio.h> so host 64-bit size_t/NULL never clashes with kernel types.h */
int printf(const char *fmt, ...);
int putchar(int c);

extern struct pcb procTable[NPROC];

/* ============================================================================
 * Minimal Mocks for Kernel Subsystems (Memory, Serial, Context Switch)
 * ============================================================================ */

static uint8_t mock_stacks[32][64];
static int mock_stack_slot = 0;
static int mock_free_count = 0;
static uint32_t mock_switch_count = 0;
static uint32_t *mock_last_old_esp = NULL;
static uint32_t mock_last_new_esp = 0;

void *stack_alloc(int32_t pid, size_t bytes) {
    (void)pid;
    (void)bytes;
    return &mock_stacks[(mock_stack_slot++) % 32][0];
}

size_t mem_reclaim_process(int32_t pid) {
    (void)pid;
    mock_free_count++;
    return 1;
}

void serial_init(void) {}

void serial_putc(char c) {
    putchar(c);
}

void serial_puts(const char *str) {
    while (*str) {
        putchar(*str++);
    }
}

char serial_getc(void) {
    return 0;
}

void context_switch(uint32_t *old_esp, uint32_t new_esp) {
    mock_switch_count++;
    mock_last_old_esp = old_esp;
    mock_last_new_esp = new_esp;
    if (old_esp != NULL && *old_esp == 0) {
        *old_esp = 0x50000u + mock_switch_count;
    }
}

static void dummy_task(void) {}

/* ============================================================================
 * Test Harness Helpers
 * ============================================================================ */

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);              \
            tests_failed++;                                                  \
            return;                                                          \
        }                                                                    \
    } while (0)

static void reset_test_env(void) {
    for (int i = 0; i < NPROC; i++) {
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
    mock_stack_slot = 0;
    mock_free_count = 0;
    mock_switch_count = 0;
    mock_last_old_esp = NULL;
    mock_last_new_esp = 0;
    scheduler_init();
}

/* ============================================================================
 * Test Suites
 * ============================================================================ */

static void test_ready_queue_fifo_and_bounds(void) {
    tests_run++;
    printf("[TEST 1] Ready queue FIFO ordering, deduplication & bounds...\n");
    reset_test_env();

    int p0 = create_proc("P0", dummy_task);
    int p1 = create_proc("P1", dummy_task);
    int p2 = create_proc("P2", dummy_task);

    CHECK(p0 >= 0 && p1 >= 0 && p2 >= 0, "create_proc failed");
    CHECK(scheduler_get_ready_count() == 3, "expected 3 ready processes");

    /* Duplicate enqueue and invalid PIDs must be ignored */
    enqueue(p0);
    enqueue(-1);
    enqueue(NPROC);
    dequeue(-1);
    dequeue(NPROC);
    CHECK(scheduler_get_ready_count() == 3, "duplicate or invalid enqueue mutated count");

    /* Remove middle element P1 and re-enqueue at tail -> order P0, P2, P1 */
    dequeue(p1);
    CHECK(scheduler_get_ready_count() == 2, "dequeue should reduce count to 2");
    enqueue(p1);
    CHECK(scheduler_get_ready_count() == 3, "re-enqueue should restore count to 3");

    scheduler_start();
    CHECK(get_current() == p0, "first scheduled process should be P0");

    for (uint32_t t = 0; t < TIME_QUANTUM; t++) {
        scheduler_tick();
    }
    CHECK(get_current() == p2, "second scheduled process should be P2");

    for (uint32_t t = 0; t < TIME_QUANTUM; t++) {
        scheduler_tick();
    }
    CHECK(get_current() == p1, "third scheduled process should be P1");

    printf("  [PASS]\n");
}

static void test_baseline_round_robin(void) {
    tests_run++;
    printf("[TEST 2] Baseline Round Robin (compile-time TIME_QUANTUM=%d)...\n", TIME_QUANTUM);
    reset_test_env();

    int a = create_proc("A", dummy_task);
    int b = create_proc("B", dummy_task);
    int c = create_proc("C", dummy_task);
    CHECK(a >= 0 && b >= 0 && c >= 0, "create_proc failed");

    scheduler_start();
    CHECK(get_current() == a, "A should start first");

    /* Run 2 full Round Robin cycles */
    for (uint32_t t = 0; t < (uint32_t)(TIME_QUANTUM * 6); t++) {
        scheduler_tick();
    }

    struct sched_proc_info ia, ib, ic;
    CHECK(scheduler_get_proc_info(a, &ia) == 0, "get_proc_info A");
    CHECK(scheduler_get_proc_info(b, &ib) == 0, "get_proc_info B");
    CHECK(scheduler_get_proc_info(c, &ic) == 0, "get_proc_info C");

    CHECK(ia.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "A ticks mismatch");
    CHECK(ib.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "B ticks mismatch");
    CHECK(ic.total_ticks == (uint32_t)(TIME_QUANTUM * 2), "C ticks mismatch");
    CHECK(scheduler_get_context_switches() == 7, "expected 1 start + 6 rotation switches");

    printf("  [PASS]\n");
}

static void test_configurable_time_quantum(void) {
    tests_run++;
    printf("[TEST 3] Runtime configurable global & per-process quantum...\n");
    reset_test_env();

    CHECK(scheduler_set_quantum(0) == -1, "quantum 0 must fail");
    CHECK(scheduler_set_quantum(MAX_TIME_QUANTUM + 1) == -1, "quantum > max must fail");
    CHECK(scheduler_set_quantum(2) == 0, "set global quantum to 2");
    CHECK(scheduler_get_quantum() == 2, "get_quantum should be 2");

    int p0 = create_proc("Fast", dummy_task);
    int p1 = create_proc("LongSlice", dummy_task);
    CHECK(p0 >= 0 && p1 >= 0, "create_proc failed");

    CHECK(scheduler_set_proc_quantum(p1, 5) == 0, "set per-proc quantum failed");
    CHECK(scheduler_set_proc_quantum(p1, MAX_TIME_QUANTUM + 5) == -1, "invalid per-proc quantum");
    CHECK(scheduler_get_proc_quantum(p0) == 2, "P0 should inherit global quantum 2");
    CHECK(scheduler_get_proc_quantum(p1) == 5, "P1 should use override quantum 5");

    scheduler_start();
    CHECK(get_current() == p0, "P0 should run first");

    CHECK(scheduler_tick() == 0, "tick 1 should not preempt P0");
    CHECK(get_current() == p0, "P0 still running after 1 tick");
    CHECK(scheduler_tick() == 1, "tick 2 should preempt P0");
    CHECK(get_current() == p1, "P1 should now run");

    for (int i = 0; i < 4; i++) {
        CHECK(scheduler_tick() == 0, "P1 should not preempt before 5 ticks");
        CHECK(get_current() == p1, "P1 should still be CURRENT");
    }
    CHECK(scheduler_tick() == 1, "tick 5 should preempt P1");
    CHECK(get_current() == p0, "P0 should resume after P1's 5-tick slice");

    /* Reset P1 back to global quantum */
    CHECK(scheduler_set_proc_quantum(p1, 0) == 0, "reset per-proc quantum failed");
    CHECK(scheduler_get_proc_quantum(p1) == 2, "P1 should inherit global quantum again");

    printf("  [PASS]\n");
}

static void test_starvation_and_aging(void) {
    tests_run++;
    printf("[TEST 4] Starvation without aging vs. anti-starvation with aging...\n");

    /* Part A: Disable aging -> LowC starves behind HighA and HighB */
    reset_test_env();
    CHECK(scheduler_set_aging(0) == 0, "disable aging");
    CHECK(scheduler_get_aging() == 0, "aging should be 0");
    CHECK(scheduler_set_quantum(2) == 0, "set quantum 2");

    int ha = create_proc("HighA", dummy_task);
    int hb = create_proc("HighB", dummy_task);
    int lc = create_proc("LowC", dummy_task);
    CHECK(scheduler_set_priority(ha, 8) == 0, "set HighA priority");
    CHECK(scheduler_set_priority(hb, 8) == 0, "set HighB priority");
    CHECK(scheduler_set_priority(lc, 2) == 0, "set LowC priority");

    scheduler_start();
    for (int t = 0; t < 20; t++) {
        scheduler_tick();
    }

    struct sched_proc_info iha, ihb, ilc;
    scheduler_get_proc_info(ha, &iha);
    scheduler_get_proc_info(hb, &ihb);
    scheduler_get_proc_info(lc, &ilc);

    CHECK(iha.total_ticks == 10 && ihb.total_ticks == 10, "HighA & HighB should share CPU");
    CHECK(ilc.total_ticks == 0 && ilc.times_scheduled == 0, "LowC must starve when aging is OFF");

    /* Part B: Enable aging -> LowC climbs in priority and gets CPU time */
    reset_test_env();
    CHECK(scheduler_set_aging(1) == 0, "enable aging");
    CHECK(scheduler_set_quantum(2) == 0, "set quantum 2");
    CHECK(scheduler_set_aging_threshold(3) == 0, "set aging threshold 3");
    CHECK(scheduler_set_aging_boost(2) == 0, "set aging boost 2");
    CHECK(scheduler_set_aging_threshold(0) == -1, "threshold 0 must fail");
    CHECK(scheduler_set_aging_boost(0) == -1, "boost 0 must fail");

    ha = create_proc("HighA", dummy_task);
    hb = create_proc("HighB", dummy_task);
    lc = create_proc("LowC", dummy_task);
    scheduler_set_priority(ha, 8);
    scheduler_set_priority(hb, 8);
    scheduler_set_priority(lc, 2);

    scheduler_start();
    int lc_ran = 0;
    int lc_finished_quantum = 0;
    for (int t = 0; t < 30; t++) {
        scheduler_tick();
        if (get_current() == lc) {
            lc_ran = 1;
        } else if (lc_ran) {
            lc_finished_quantum = 1;
            break;
        }
    }

    scheduler_get_proc_info(lc, &ilc);
    CHECK(lc_ran == 1, "LowC should be scheduled via aging");
    CHECK(lc_finished_quantum == 1, "LowC should complete its slice and switch out");
    CHECK(ilc.age_boosts >= 3, "LowC should have accumulated multiple aging boosts");
    CHECK(ilc.total_ticks >= 2, "LowC should have executed for a full quantum");
    CHECK(scheduler_get_effective_priority(lc) == 2,
          "effective priority must reset to base_priority after running");

    printf("  [PASS]\n");
}

static void test_process_ipc_block_and_terminate_integration(void) {
    tests_run++;
    printf("[TEST 5] Squad B process.c integration (IPC block/unblock, terminate, status)...\n");
    reset_test_env();

    int sender = create_proc("Sender", dummy_task);
    int receiver = create_proc("Receiver", dummy_task);
    CHECK(sender >= 0 && receiver >= 0, "create_proc failed");

    scheduler_start();
    CHECK(get_current() == sender, "Sender starts");

    /* Switch to Receiver */
    for (uint32_t t = 0; t < TIME_QUANTUM; t++) {
        scheduler_tick();
    }
    CHECK(get_current() == receiver, "Receiver is now CURRENT");

    /* Receiver tries empty recv_msg -> transitions to BLOCKED, then yields */
    int msg = 0;
    CHECK(recv_msg(receiver, &msg) == 1, "recv_msg on empty queue must return 1 and block");
    CHECK(get_state(receiver) == BLOCKED, "Receiver state must be BLOCKED");
    yield();

    CHECK(get_current() == sender, "Sender should resume when Receiver blocks");
    CHECK(procTable[receiver].esp != 0, "Receiver ESP must be saved when blocking");
    CHECK(scheduler_get_ready_count() == 0, "BLOCKED Receiver must not be in ready queue");

    /* Sender sends message -> Receiver unblocks into READY queue */
    CHECK(send_msg(receiver, 42) == 0, "send_msg failed");
    CHECK(get_state(receiver) == READY, "Receiver should wake to READY");
    CHECK(scheduler_get_ready_count() == 1, "Receiver should be back in ready queue");

    /* Advance quantum -> Receiver runs and consumes message 42 */
    for (uint32_t t = 0; t < TIME_QUANTUM; t++) {
        scheduler_tick();
    }
    CHECK(get_current() == receiver, "Receiver should be scheduled again");
    CHECK(recv_msg(receiver, &msg) == 0 && msg == 42, "Receiver should receive 42");

    /* External termination of READY Sender should prune it from ready queue */
    CHECK(terminate_process(sender) == 0, "terminate_process failed");
    CHECK(scheduler_get_ready_count() == 0, "terminated Sender must be pruned from ready queue");

    scheduler_print_status();
    printf("  [PASS]\n");
}

int main(void) {
    printf("Running kacchiOS Scheduler & Aging Test Suite...\n\n");

    test_ready_queue_fifo_and_bounds();
    test_baseline_round_robin();
    test_configurable_time_quantum();
    test_starvation_and_aging();
    test_process_ipc_block_and_terminate_integration();

    printf("\nSummary: %d/%d test suites passed.\n", tests_run - tests_failed, tests_run);
    return (tests_failed == 0) ? 0 : 1;
}
