#include "process.h"
#include "string.h"
#include "memory.h"
#include "scheduler.h"
#include "serial.h"

struct pcb procTable [NPROC];

/* ---------- helpers (file-local) ---------- */

static int valid_pid(int pid) {
    return pid >= 0 && pid < NPROC;
}

static void msgq_reset(int pid) {
    procTable[pid].msg_head = 0;
    procTable[pid].msg_tail = 0;
    procTable[pid].msg_count = 0;
}

static void print_int(int n) {
    char buf[12];
    int i = 0;
    if (n < 0) {
        serial_putc('-');
        n = -n;
    }
    if (n == 0) buf[i++] = '0';
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }
    while (i > 0) serial_putc(buf[--i]);
}

/* ---------- core process manager ---------- */

int create_proc(char *name, void (*entry)(void)) {
    int id = -1;
    for(int i = 0; i < NPROC; i++) {
        if (procTable[i].state == TERMINATED) {
            id = i;
            break;
        }
    }
    
    if (id == -1) {
        // all processes booked
        return -1;
    }

    if (strlen(name) >= NAME_LENGTH) {
        // name too large
        return -1;
    }

    /* Stack comes from the memory manager and is owned by this pid.
     * Its size must match what the scheduler uses to build the first frame. */
    if (!(procTable[id].stack_base = stack_alloc(id, DEFAULT_STACK_SIZE))) {
        return -1; // NULL = out of memory
    }
    procTable[id].esp = 0; // scheduler builds the first stack frame on first run

    strcpy(procTable[id].name, name);
    procTable[id].pid = id;
    procTable[id].state = READY;
    procTable[id].entry = entry;
    msgq_reset(id);
    enqueue(id);

    return id;
}

int get_state(int pid) {
    if (!valid_pid(pid)) {
        // invalid pid
        return -1;
    }
    return procTable[pid].state;
}

int set_state(int pid, int state) {
    if (!valid_pid(pid)) {
        // invalid pid
        return -1;
    }
    if (state < TERMINATED || state > BLOCKED) {
        // invalid state
        return -1;
    }
    procTable[pid].state = state;
    return 0;
}

int terminate_process(int pid) {
    if (!valid_pid(pid)) return -1;
    if (procTable[pid].state == TERMINATED) return -1;
    if (procTable[pid].state == READY) dequeue(pid); // must never be picked again
    mem_reclaim_process(pid); // frees its stack AND any heap blocks it still owns
    procTable[pid].stack_base = 0;
    msgq_reset(pid);
    return set_state(pid, TERMINATED);
}

/*
 * Register the code that kmain() is already running (on the boot stack) as
 * the null process. It takes pid 0, so create_proc() never uses slot 0.
 * Returns 0 on success, -1 if slot 0 is already in use.
 */
int create_null_proc(void) {
    if (procTable[0].state != TERMINATED) return -1;
    strcpy(procTable[0].name, "null");
    procTable[0].pid = 0;
    procTable[0].state = CURRENT;
    procTable[0].entry = NULL;
    procTable[0].stack_base = NULL; // uses the boot stack from boot.S
    procTable[0].esp = 0;
    msgq_reset(0);
    return 0;
}

int get_current(void) {
    int id = -1;
    for(int i = 0; i < NPROC; i++) {
        if (procTable[i].state == CURRENT) {
            id = i;
            break;
        }
    }

    if (id == -1) {
        // no process is currently running
        return -1;
    }

    return id;
}

/* ---------- BLOCKED state ---------- */

/*
 * Move a process to BLOCKED.
 * Allowed from: CURRENT, READY.
 * A READY process is taken out of the ready queue first.
 * Returns 0 on success, -1 on invalid pid or invalid transition.
 */
int block_process(int pid) {
    if (!valid_pid(pid)) return -1;

    int st = procTable[pid].state;
    if (st != CURRENT && st != READY) return -1;

    if (st == READY) dequeue(pid);
    return set_state(pid, BLOCKED);
}

/*
 * Move a BLOCKED process back to READY and put it in the ready queue.
 * Allowed from: BLOCKED only.
 * Returns 0 on success, -1 on invalid pid or invalid transition.
 */
int unblock_process(int pid) {
    if (!valid_pid(pid)) return -1;
    if (procTable[pid].state != BLOCKED) return -1;

    set_state(pid, READY);
    enqueue(pid);
    return 0;
}

/* ---------- utility functions ---------- */

const char *state_name(int state) {
    switch (state) {
        case TERMINATED: return "TERMINATED";
        case READY:      return "READY";
        case CURRENT:    return "CURRENT";
        case BLOCKED:    return "BLOCKED";
        default:         return "UNKNOWN";
    }
}

/* Find a live (non-terminated) process by name. Returns pid or -1. */
int get_pid_by_name(const char *name) {
    for (int i = 0; i < NPROC; i++) {
        if (procTable[i].state != TERMINATED &&
            strcmp(procTable[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

/* Number of live (non-terminated) processes. */
int proc_count(void) {
    int n = 0;
    for (int i = 0; i < NPROC; i++) {
        if (procTable[i].state != TERMINATED) n++;
    }
    return n;
}

/* Print the process table on the serial console (debugging aid). */
void print_proc_table(void) {
    serial_puts("PID  NAME             STATE       MSGS\n");
    for (int i = 0; i < NPROC; i++) {
        if (procTable[i].state == TERMINATED) continue;

        print_int(procTable[i].pid);
        serial_puts("    ");
        serial_puts(procTable[i].name);
        for (size_t k = strlen(procTable[i].name); k < NAME_LENGTH; k++)
            serial_putc(' ');
        const char *s = state_name(procTable[i].state);
        serial_puts(s);
        for (size_t k = strlen(s); k < 12; k++)
            serial_putc(' ');
        print_int(procTable[i].msg_count);
        serial_puts("\n");
    }
}

/* ---------- IPC: message queue ---------- */

/*
 * Send an int message to dest_pid.
 * If dest is BLOCKED waiting for a message, it is woken up (-> READY).
 * Returns 0 ok, -1 invalid/terminated destination, -2 queue full.
 */
int send_msg(int dest_pid, int msg) {
    if (!valid_pid(dest_pid)) return -1;

    struct pcb *p = &procTable[dest_pid];
    if (p->state == TERMINATED) return -1;
    if (p->msg_count == MSGQ_SIZE) return -2;

    p->msgq[p->msg_tail] = msg;
    p->msg_tail = (p->msg_tail + 1) % MSGQ_SIZE;
    p->msg_count++;

    if (p->state == BLOCKED) unblock_process(dest_pid);
    return 0;
}

/*
 * Receive a message for process pid (the caller).
 * Returns 0 and stores the message in *msg if one was waiting.
 * Returns 1 if the queue is empty: the process is moved to BLOCKED and
 * the caller should call recv_msg again once it is woken up by send_msg.
 * Returns -1 on invalid pid / null msg / terminated process.
 */
int recv_msg(int pid, int *msg) {
    if (!valid_pid(pid) || msg == NULL) return -1;

    struct pcb *p = &procTable[pid];
    if (p->state == TERMINATED) return -1;

    if (p->msg_count == 0) {
        block_process(pid);
        return 1;
    }

    *msg = p->msgq[p->msg_head];
    p->msg_head = (p->msg_head + 1) % MSGQ_SIZE;
    p->msg_count--;
    return 0;
}

/* Number of messages waiting for pid, or -1 on invalid pid. */
int msg_pending(int pid) {
    if (!valid_pid(pid)) return -1;
    return procTable[pid].msg_count;
}
