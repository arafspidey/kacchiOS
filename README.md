# kacchiOS

A minimal educational bare-metal operating system for 32-bit x86, developed to demonstrate core operating-system concepts.

## Overview

kacchiOS boots into a small kernel and provides serial-console I/O, memory management, process management, inter-process communication, and preemptive CPU scheduling.

### Features

- **Boot and kernel startup:** Multiboot-compatible startup for 32-bit x86.
- **Serial I/O:** Console input/output through the COM1 serial port.
- **Memory manager:**
  - Stack and heap allocation/deallocation.
  - 16-byte aligned first-fit allocation.
  - Free-block splitting and adjacent-block coalescing.
  - Per-process memory ownership and reclamation.
  - Memory usage statistics and self-test support.
- **Process manager:**
  - Process table and process control blocks (PCBs).
  - Process creation, state management, and termination.
  - `CURRENT`, `READY`, `BLOCKED`, and `TERMINATED` states.
  - Process lookup and process-table diagnostics.
- **Inter-process communication (IPC):** Bounded per-process message queues.
- **Scheduler:**
  - Preemptive Round Robin scheduling.
  - x86 context switching.
  - Configurable global and per-process time quantum.
  - Priority aging to reduce starvation.
  - Scheduling statistics and diagnostics.
- **Interrupt and timer support:** Timer-driven scheduling and preemption.

A running process's stack is reclaimed only after the CPU has switched to another stack. This avoids releasing memory that is still being used by the processor.

## Requirements

The build uses a 32-bit x86 freestanding toolchain.

On Ubuntu/Debian, install the required packages:

```bash
sudo apt update
sudo apt install build-essential gcc-multilib qemu-system-x86
```

The project Makefile uses:

- `gcc` to compile C source files.
- `as` and `ld` for assembly and linking.
- `qemu-system-i386` to run the kernel.
- `python3` for the packaging target.

## Build and Run

Clone the repository:

```bash
git clone <repository-url>
cd kacchiOS
```

Build the kernel:

```bash
make clean
make
```

This produces `kernel.elf`.

Run in QEMU with serial output in the terminal:

```bash
make run
```

Run with a VGA window:

```bash
make run-vga
```

Start QEMU in debug mode, waiting for a GDB connection:

```bash
make debug
```

The kernel uses the serial console. Enter `help` in the console to view the commands supported by the kernel shell.

## Run Tests

Run the host-side scheduler and process integration tests:

```bash
make test-scheduler
```

The test target builds and runs the host test executable. It does not replace testing the kernel in QEMU.

## Scheduler Configuration

The scheduler settings can be overridden when building:

| Make variable | Default | Description |
|---|---:|---|
| `TIME_QUANTUM` | `4` | Default Round Robin time slice in timer ticks |
| `AGING_ENABLED` | `1` | Set to `1` to enable aging, `0` to disable it |
| `AGING_THRESHOLD` | `5` | Waiting ticks before an aging boost |
| `AGING_BOOST` | `1` | Priority increment applied per aging step |

Example:

```bash
make clean
make TIME_QUANTUM=6 AGING_ENABLED=1 AGING_THRESHOLD=3 AGING_BOOST=1
```

## Project Structure

```text
kacchiOS/
├── boot.S
├── context_switch.S
├── isr.S
├── kernel.c
├── memory.c
├── memory.h
├── process.c
├── process.h
├── scheduler.c
├── scheduler.h
├── interrupts.c
├── interrupts.h
├── timer.c
├── timer.h
├── serial.c
├── serial.h
├── string.c
├── string.h
├── types.h
├── link.ld
├── Makefile
├── tests/
│   ├── test_scheduler.c
│   ├── host_runner.c
│   └── run_host_tests.sh
└── docs/
    ├── CONTEXT_SWITCH.md
    ├── MEMORY_MANAGER.md
    └── ...
```

## Useful Make Targets

| Command | Purpose |
|---|---|
| `make` or `make all` | Build `kernel.elf` |
| `make run` | Run in QEMU with serial output |
| `make run-vga` | Run in QEMU with a VGA window |
| `make debug` | Start QEMU and wait for GDB |
| `make test-scheduler` | Run host-side scheduler/process tests |
| `make package` | Create the submission directory and ZIP archive |
| `make clean` | Remove generated build, test, and package files |
| `make help` | Display available Makefile help |

## Documentation

Additional design and implementation notes are available in the `docs/` directory. The memory manager design is also described in `MEMORY_MANAGER.md`.

## License

This project is distributed under the MIT License. See [LICENSE](LICENSE).

## Acknowledgements

Developed as an educational operating-systems project, with reference to the OSDev community and educational operating-system resources such as XINU.
