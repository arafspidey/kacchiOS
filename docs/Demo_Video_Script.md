# kacchiOS Final Demo Video Recording Guide & Narration Script

> **Deliverable:** `video/Demo_Video.mp4` (Member 6: Advanced Scheduler & Build)
> **Target Duration:** ~4 minutes 30 seconds (1080p, 30 fps, MP4/H.264)

---

## 1. Windows Build & QEMU Boot Setup (WSL Ubuntu)

Because `kacchiOS` targets 32-bit ELF (`elf32-i386`) and boots in `qemu-system-i386`, install WSL Ubuntu once on Windows before recording the live boot demo (after Squad A and Member 5 merge into `main`):

```powershell
# 1. Run in an elevated PowerShell window:
wsl --install -d Ubuntu
```

Inside the **Ubuntu WSL** terminal, install the 32-bit toolchain and QEMU:

```bash
sudo apt-get update
sudo apt-get install -y build-essential gcc-multilib qemu-system-x86 make python3 zip
```

Navigate to the repository and test building/running:

```bash
cd "/mnt/d/My Things/CSE 3-2/CSE 3200 Project/OS project/kacchiOS"

# Verify scheduler host unit tests pass
make test-scheduler

# Clean and build kernel.elf with custom configurable quantum & aging flags
make clean
make TIME_QUANTUM=6 AGING_THRESHOLD=4 AGING_BOOST=1

# Boot kacchiOS in QEMU (serial console output)
make run
# Exit QEMU with: Ctrl+A, then X
```

---

## 2. Recommended OBS Studio Recording Settings

1. **Resolution:** Base & Output `1920x1080` at `30 fps`.
2. **Output Format:** `MPEG-4 (.mp4)` with Video Encoder `x264` or hardware `NVENC H.264`, Rate Control `CRF 18–20` (crisp terminal text).
3. **Audio:** Mic input with Noise Suppression filter enabled; keep system alerts muted.
4. **Layout:** Split screen or clean single terminal window with font size `14–16 pt` (high contrast dark theme) so every `serial_puts` line and `Makefile` command is readable.
5. **Save Output As:** `kacchiOS/video/Demo_Video.mp4`.

---

## 3. Timed Narration Script & Terminal Checklist (~4:30)

### Segment 1 — Introduction & Project Overview (0:00 – 0:35)
- **On Screen:** Show `kacchiOS/` directory structure and `git log --oneline -n 8`.
- **Commands:**
  ```bash
  ls -la
  make help
  ```
- **Narration:**
  > "Hello everyone, this is our final demonstration of **kacchiOS**, a minimal 32-bit baremetal operating system extended by our 6-member team across three subsystems: Memory Management, Process Management, and Scheduling. I am Member 6, responsible for the Advanced Scheduler, Makefile build integration, and packaging. Let's start by looking at our build targets with `make help`, which exposes compile-time flags for `TIME_QUANTUM`, `AGING_ENABLED`, `AGING_THRESHOLD`, and `AGING_BOOST`."

### Segment 2 — Configurable Build & Booting kacchiOS in QEMU (0:35 – 1:25)
- **On Screen:** Run `make clean && make TIME_QUANTUM=4 AGING_ENABLED=1 AGING_THRESHOLD=5` and `make run`.
- **Commands:**
  ```bash
  make clean
  make TIME_QUANTUM=4 AGING_ENABLED=1 AGING_THRESHOLD=5
  make run
  ```
- **Narration:**
  > "Here we compile the 32-bit ELF kernel (`kernel.elf`) from `boot.S`, `context_switch.S`, and our C modules using `Makefile` overrides for the default 4-tick quantum and priority aging parameters. Now we launch `make run` to boot `kernel.elf` inside QEMU over COM1 serial. As you can see, Multiboot hands off to `boot.S`, clears `.bss`, initializes serial I/O, and brings up our kernel prompt and processes."

### Segment 3 — Memory Management & Process/IPC Subsystems (1:25 – 2:30)
- **On Screen:** Demonstrate Squad A (`memory.c/.h`) and Squad B (`process.c/.h`) features in the running OS / code walkthrough (`print_proc_table`, `send_msg`/`recv_msg`, `BLOCKED` state).
- **Show / Mention:**
  - Stack & heap allocation/deallocation (`alloc_stack`, `free_stack`, and Squad A's allocator).
  - PCB table (`NPROC=8`), process creation (`create_proc`), state transitions (`READY` -> `CURRENT` -> `BLOCKED` -> `READY` -> `TERMINATED`).
  - IPC circular message queue (`send_msg` waking a `BLOCKED` receiver from `recv_msg`).
- **Narration:**
  > "Next, let's highlight our teammates' subsystems. Squad A implemented stack and heap memory allocation and deallocation so each process gets an isolated kernel stack freed upon termination. Squad B implemented the Process Control Block table, `READY`, `CURRENT`, `BLOCKED`, and `TERMINATED` state transitions, utility diagnostics like `print_proc_table`, and circular-queue IPC where `recv_msg` blocks a waiting receiver and `send_msg` wakes it back into the ready queue."

### Segment 4 — Context Switch, Configurable Time Quantum & Priority Aging (2:30 – 3:55)
- **On Screen:** Show `context_switch.S` briefly, then run `make test-scheduler` (and re-run with overridden `TIME_QUANTUM=6 AGING_THRESHOLD=3`) or the live QEMU scheduler demo command.
- **Commands:**
  ```bash
  make test-scheduler
  make test-scheduler TIME_QUANTUM=6 AGING_THRESHOLD=3
  ```
- **Narration:**
  > "Now let's look at Squad C's scheduler. In `context_switch.S`, `context_switch(old_esp, new_esp)` pushes `EFLAGS` and callee-saved registers, saves the outgoing stack pointer, loads the next process's `ESP`, and returns straight into the next task.
  >
  > On top of baseline FIFO Round Robin, we implemented two advanced features:
  > 1. **Configurable Time Quantum:** Global quantum can be configured at compile time via `make TIME_QUANTUM=...` or at runtime via `scheduler_set_quantum()`, and individual processes can even override their slice with `scheduler_set_proc_quantum()`.
  > 2. **Priority Aging (Anti-Starvation):** Without aging, two high-priority processes (`HighA`, `HighB`) starve a low-priority process (`LowC`), leaving `LowC` at 0 ticks. With aging enabled, every tick a `READY` process waits increments `wait_ticks`; once it reaches `AGING_THRESHOLD`, `scheduler_apply_aging()` boosts its `effective_priority` toward `PRIORITY_MAX`. As verified in Test 4, `LowC` climbs in priority, wins the CPU, completes its quantum, and then resets its effective priority back to `base_priority`."

### Segment 5 — Final Submission Packaging & Wrap-up (3:55 – 4:30)
- **On Screen:** Run `make package` and inspect `dist/`.
- **Commands:**
  ```bash
  make package
  ls -lh dist/
  ```
- **Narration:**
  > "Finally, running `make package` stages the exact submission hierarchy—`src/`, `docs/`, and `video/`—and bundles them into our final submission ZIP archive. That concludes our kacchiOS demonstration. Thank you for watching!"

---

## 4. Pre-Submission Checklist (Member 6)
- [ ] Merge Squad A (`memory.c/.h`), Squad B (`process.c/.h`), and Squad C (`scheduler.c/.h`, `context_switch.S`, `Makefile`) onto `main`.
- [ ] Confirm `make clean && make && make run` boots cleanly in QEMU.
- [ ] Confirm `make test-scheduler` passes all 5 test suites.
- [ ] Record and save `video/Demo_Video.mp4`.
- [ ] Collect `docs/Checklist.pdf`, `docs/Project_Report.pdf`, and `docs/Individual_Contribution.pdf`.
- [ ] Run `make package PACKAGE_NAME=Series_XX_Section_X_Group_XX_kacchiOS` (replacing `XX`/`X` with your actual series, section, and group) and verify the generated `.zip` hierarchy.
