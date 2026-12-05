# Context switch and Round Robin: running on real hardware

**Author:** Shuvo Dip · **Branch:** `shuvo-context-switch` · **Role:** Core Scheduler (context switch and baseline Round Robin)

The scheduler logic (`scheduler.c`, `context_switch.S`) was already written and passed its host unit tests. This change makes the kernel actually use it. A hardware timer now pre-empts processes, the boot code becomes the null process, and all three managers are linked into one kernel that boots in QEMU.

## What was added or changed

| File | Change |
|---|---|
| `interrupts.c/.h` (new) | GDT (flat code and data segments), IDT (CPU exceptions 0–31 and timer vector 32), 8259 PIC remap, `irq_disable()`/`irq_restore()` critical sections. A CPU exception kills only the faulty process. |
| `isr.S` (new) | Assembly entry stubs: `pusha` → C handler → `popa` → `iret`. |
| `timer.c/.h` (new) | PIT channel 0 at 100 Hz (1 tick = 10 ms). Each tick calls `scheduler_tick()`. |
| `scheduler.c/.h` | `schedule()` runs with interrupts off. New processes switch interrupts on in `proc_trampoline`. The null process runs only when nothing else is READY and never ages. Idle CPU switches to waiting work at once. |
| `process.c/.h` | `create_proc()` gets its stack from the memory manager (`stack_alloc`). `terminate_process()` dequeues and frees stack **and** heap (`mem_reclaim_process`). New `create_null_proc()` makes kmain pid 0. |
| `kernel.c` | Boot order, shell commands and demos (`run rr`, `run starve`, `run ipc`, `run crash`). |
| `Makefile` | New objects added. `memory_test.o` linked so `memtest`/`memstat` work. |
| `tests/test_scheduler.c` | Mocks renamed to the memory manager's real API (`stack_alloc`, `mem_reclaim_process`). All 5 suites still pass. |

## How a context switch happens

```
timer IRQ0 ──► irq0_stub (pusha) ──► timer_handler ──► scheduler_tick
                                                          │ quantum used up?
                                                          ▼
                                                      schedule()
                    old process: CURRENT → READY, back of the ready queue
                    pick next: highest effective priority, FIFO on ties
                                                          ▼
                                       context_switch(&old->esp, new->esp)
```

`context_switch` pushes EFLAGS, EBP, EBX, ESI and EDI onto the **old** process's stack and saves ESP in its PCB. It then loads the **new** process's ESP, pops the same registers and `ret`s into the new process. EAX, ECX and EDX are not saved because the C calling convention already treats them as destroyed by a function call. EIP is the return address that `call` already pushed.

A brand-new process has never run, so the scheduler builds a fake frame on its stack (`scheduler_init_stack`). The first `ret` then "returns" into `proc_trampoline`, which enables interrupts, calls the process function and terminates the process when it returns.

## Why interrupts are switched off in `schedule()`

`schedule()` can be entered from a process (`yield`, waiting for a message) **and** from the timer interrupt. If the timer fired halfway through a ready-queue update, the queue would be corrupted. With one CPU, "interrupts off" means nobody else can run.

## Process states seen in the demos

| Demo | Shows |
|---|---|
| `run rr` | 3 equal processes take turns A→B→C. The table shows A CURRENT and B, C READY. |
| `run starve` | With `aging off` the low-priority process waits until the hog finishes. With `aging on` it gets the CPU in between. |
| `run ipc` | Consumer is BLOCKED until `send_msg` wakes it (READY). |
| `run crash` | Divide by zero: that process is terminated, the OS keeps running. |

Try `quantum 2` before `run rr`: more context switches for the same work.

## Build and test

```sh
make clean && make && make run      # boot in QEMU (Ctrl+C to quit)
make test-scheduler                 # scheduler host unit tests (5 suites)
sh tests/run_host_tests.sh          # memory manager host tests
```
