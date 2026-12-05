/* kernel.c - Kernel entry point, null process and demo shell
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 *
 * Boot order:
 *   serial -> memory manager -> scheduler -> null process (pid 0)
 *          -> interrupts (GDT/IDT/PIC) -> timer (100 Hz) -> sti
 *
 * From then on the timer interrupt drives pre-emptive Round Robin:
 * every TIME_QUANTUM ticks the running process is switched out with a
 * context switch. kmain itself becomes the null process: it runs the
 * shell and only gets the CPU when no other process is READY.
 */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "memory.h"
#include "process.h"
#include "scheduler.h"
#include "interrupts.h"
#include "timer.h"

#define MAX_INPUT 128

extern struct pcb procTable[NPROC];

/* ============================================================ helpers === */

static void print_int(int n) {
    char buf[12];
    int i = 0;
    unsigned int u = (n < 0) ? -(unsigned int)n : (unsigned int)n;
    do { buf[i++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (n < 0) buf[i++] = '-';
    while (i) serial_putc(buf[--i]);
}

static int parse_int(const char *s) {
    int sign = 1, n = 0;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return sign * n;
}

/* "kill 3" -> returns pointer to "3" (or "" if there is no argument) */
static const char *arg_of(const char *cmd, const char *line) {
    size_t n = strlen(cmd);
    for (size_t i = 0; i < n; i++) {
        if (line[i] != cmd[i]) return NULL;
    }
    if (line[n] == '\0') return line + n;
    if (line[n] != ' ') return NULL;
    return line + n + 1;
}

/* Print one line without another process cutting into it */
static void say(const char *who, const char *msg, int n, const char *tail) {
    uint32_t flags = irq_disable();
    serial_puts("  [");
    serial_puts(who);
    serial_puts("] ");
    serial_puts(msg);
    if (n >= 0) print_int(n);
    serial_puts(tail);
    irq_restore(flags);
}

static int start(char *name, void (*fn)(void), int prio) {
    int pid = create_proc(name, fn);
    if (pid < 0) {
        serial_puts("  could not create process (table or memory full)\n");
        return -1;
    }
    scheduler_set_priority(pid, prio);
    serial_puts("  created ");
    serial_puts(name);
    serial_puts(" pid=");
    print_int(pid);
    serial_puts(" priority=");
    print_int(prio);
    serial_puts("\n");
    return pid;
}

/* ============================================================== demos === */

/* run rr: three equal processes share the CPU (Round Robin) */
static void worker(void) {
    int pid = get_current();
    for (int i = 1; i <= 5; i++) {
        uint32_t flags = irq_disable();
        serial_puts("  [");
        serial_puts(procTable[pid].name);
        serial_puts("] step ");
        print_int(i);
        serial_puts("/5   context switches so far: ");
        print_int((int)scheduler_get_context_switches());
        serial_puts("\n");
        if (pid == 1 && i == 2) {
            serial_puts("  [A] process table right now (B and C wait in READY):\n");
            print_proc_table();
        }
        irq_restore(flags);
        timer_wait(20);              /* CPU work: 20 ticks = 5 quanta of 4 */
    }
}

/* run starve: high-priority CPU hog vs. low-priority process (aging demo) */
static void hog(void) {
    for (int i = 1; i <= 8; i++) {
        say("hog  prio 8", "working ", i, "/8\n");
        timer_wait(25);
    }
}

static void lowprio(void) {
    for (int i = 1; i <= 3; i++) {
        say("low  prio 2", "got the CPU! ", i, "/3\n");
        timer_wait(5);
    }
}

/* run ipc: producer sends numbers to a consumer (BLOCKED while waiting) */
static int consumer_pid = -1;

static void consumer(void) {
    int me = get_current();
    int msg;
    while (1) {
        uint32_t flags = irq_disable();
        while (recv_msg(me, &msg) == 1) {
            yield();                 /* BLOCKED: give the CPU away until send_msg */
        }
        irq_restore(flags);

        if (msg < 0) {
            say("consumer", "got STOP, exiting", -1, "\n");
            return;
        }
        say("consumer", "received ", msg, "\n");
    }
}

static void producer(void) {
    uint32_t flags = irq_disable();
    serial_puts("  [producer] process table (consumer is BLOCKED on an empty queue):\n");
    print_proc_table();
    irq_restore(flags);

    for (int i = 1; i <= 5; i++) {
        say("producer", "sending ", i * 10, "\n");
        send_msg(consumer_pid, i * 10);
        timer_wait(30);
    }
    send_msg(consumer_pid, -1);      /* tell the consumer to stop */
}

/* run crash: a buggy process; the kernel kills it and keeps running */
static void crasher(void) {
    say("crash", "dividing by zero...", -1, "\n");
    volatile int zero = 0;
    volatile int x = 10 / zero;
    (void)x;
}

static void run_demo(const char *name) {
    if (strcmp(name, "rr") == 0) {
        serial_puts("Round Robin: 3 equal processes, quantum = ");
        print_int((int)scheduler_get_quantum());
        serial_puts(" ticks\n");
        start("A", worker, PRIORITY_DEFAULT);
        start("B", worker, PRIORITY_DEFAULT);
        start("C", worker, PRIORITY_DEFAULT);
    } else if (strcmp(name, "starve") == 0) {
        serial_puts("Aging is ");
        serial_puts(scheduler_get_aging() ? "ON" : "OFF");
        serial_puts(": hog (priority 8) vs low (priority 2)\n");
        start("hog", hog, 8);
        start("low", lowprio, 2);
    } else if (strcmp(name, "ipc") == 0) {
        consumer_pid = start("consumer", consumer, PRIORITY_DEFAULT);
        start("producer", producer, PRIORITY_DEFAULT);
    } else if (strcmp(name, "crash") == 0) {
        start("crash", crasher, PRIORITY_DEFAULT);
    } else {
        serial_puts("usage: run rr | starve | ipc | crash\n");
    }
}

/* =========================================================== commands === */

static void help(void) {
    serial_puts(
        "  run rr|starve|ipc|crash  start a demo\n"
        "  ps                       process table (process manager)\n"
        "  sched                    scheduler status\n"
        "  kill <pid>               terminate a process\n"
        "  quantum [ticks]          show / set time quantum (1 tick = 10 ms)\n"
        "  aging on|off             switch priority aging\n"
        "  memstat                  memory usage\n"
        "  memtest                  memory manager self-test (when idle)\n"
        "  stats                    uptime and context switches\n");
}

static void execute(const char *line) {
    const char *a;

    if (strcmp(line, "help") == 0) {
        help();
    } else if (strcmp(line, "ps") == 0) {
        print_proc_table();
    } else if (strcmp(line, "sched") == 0) {
        scheduler_print_status();
    } else if ((a = arg_of("run", line)) != NULL) {
        run_demo(a);
    } else if ((a = arg_of("kill", line)) != NULL && *a) {
        int pid = parse_int(a);
        if (pid == 0) {
            serial_puts("the null process cannot be killed\n");
        } else if (terminate_process(pid) == 0) {
            serial_puts("process terminated, its memory was freed\n");
        } else {
            serial_puts("no such process\n");
        }
    } else if ((a = arg_of("quantum", line)) != NULL) {
        if (*a && scheduler_set_quantum((uint32_t)parse_int(a)) != 0) {
            serial_puts("quantum must be 1-100 ticks\n");
        }
        serial_puts("time quantum = ");
        print_int((int)scheduler_get_quantum());
        serial_puts(" ticks\n");
    } else if ((a = arg_of("aging", line)) != NULL) {
        if (*a) scheduler_set_aging(strcmp(a, "on") == 0);
        serial_puts("aging is ");
        serial_puts(scheduler_get_aging() ? "ON\n" : "OFF\n");
    } else if (strcmp(line, "memstat") == 0) {
        mem_print_stats();
    } else if (strcmp(line, "memtest") == 0) {
        if (proc_count() > 1) {
            serial_puts("memtest needs an idle system (wait for processes to finish)\n");
        } else {
            mem_selftest();
        }
    } else if (strcmp(line, "stats") == 0) {
        serial_puts("uptime: ");
        print_int((int)(timer_ticks() / TIMER_HZ));
        serial_puts(" s   context switches: ");
        print_int((int)scheduler_get_context_switches());
        serial_puts("   processes: ");
        print_int(proc_count());
        serial_puts("\n");
    } else if (line[0] != '\0') {
        serial_puts("unknown command (try 'help')\n");
    }
}

/* ============================================================== kmain === */

void kmain(void) {
    char input[MAX_INPUT];
    int pos = 0;

    /* Initialize hardware */
    serial_init();

    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("    kacchiOS - Minimal Baremetal OS\n");
    serial_puts("========================================\n");
    serial_puts("Hello from kacchiOS!\n");

    mem_init();
    serial_puts("[ OK ] Memory manager\n");

    scheduler_init();
    create_null_proc();                       /* kmain becomes pid 0 */
    scheduler_set_null_process(0);
    scheduler_set_priority(0, PRIORITY_MIN);
    serial_puts("[ OK ] Process manager + scheduler (null process = pid 0)\n");

    interrupts_init();
    timer_init(TIMER_HZ);
    serial_puts("[ OK ] Timer interrupt (100 Hz) -> pre-emptive Round Robin\n");

    irq_enable();                             /* the timer starts ticking now */
    serial_puts("Running null process... type 'help'\n\n");

    /* Main loop - the "null process" (runs only when nobody else is READY) */
    while (1) {
        serial_puts("kacchiOS> ");
        pos = 0;

        /* Read input line */
        while (1) {
            char c = serial_getc();

            /* Handle Enter key */
            if (c == '\r' || c == '\n') {
                input[pos] = '\0';
                serial_puts("\n");
                break;
            }
            /* Handle Backspace */
            else if ((c == '\b' || c == 0x7F) && pos > 0) {
                pos--;
                serial_puts("\b \b");  /* Erase character on screen */
            }
            /* Handle normal characters */
            else if (c >= 32 && c < 127 && pos < MAX_INPUT - 1) {
                input[pos++] = c;
                serial_putc(c);  /* Echo character */
            }
        }

        execute(input);
    }
}
