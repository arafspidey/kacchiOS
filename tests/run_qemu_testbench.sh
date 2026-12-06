#!/bin/sh
# End-to-end QEMU + Host Testbench verification script for WSL / Linux.
set -eu

cd "$(dirname "$0")/../src"

echo "=== Step 1: Clean & Run Full Host Testbench ==="
make clean
make testbench
make testbench TIME_QUANTUM=6 AGING_THRESHOLD=3 AGING_BOOST=2

echo "=== Step 2: Build 32-bit ELF Kernel ==="
make clean
make

LOG_FILE=$(mktemp)
trap 'rm -f "$LOG_FILE"' EXIT

echo "=== Step 3: Boot kernel.elf in QEMU & Exercise All Live Features ==="
(
  sleep 1
  echo "help"
  sleep 1
  echo "memtest"
  sleep 1
  echo "quantum 2"
  sleep 1
  echo "run rr"
  sleep 4
  echo "aging off"
  sleep 1
  echo "run starve"
  sleep 4
  echo "aging on"
  sleep 1
  echo "run starve"
  sleep 4
  echo "run ipc"
  sleep 3
  echo "run crash"
  sleep 1
  echo "sched"
  sleep 1
  echo "ps"
  sleep 1
  echo "stats"
  sleep 1
  echo "memstat"
  sleep 1
) | timeout 30s make run > "$LOG_FILE" 2>&1 || true

cat "$LOG_FILE"

echo ""
echo "=== Step 4: Checking Expected Live Kernel Outputs ==="
check_marker() {
  if grep -q "$1" "$LOG_FILE"; then
    echo "  [PASS] Found: $1"
  else
    echo "  [FAIL] Missing: $1"
    exit 1
  fi
}

check_marker "\[ OK \] Memory manager"
check_marker "\[ OK \] Process manager + scheduler"
check_marker "\[ OK \] Timer interrupt (100 Hz)"
check_marker "Self-test failures: 0"
check_marker "time quantum = 2 ticks"
check_marker "got the CPU!"
check_marker "received 50"
check_marker "Process terminated, kacchiOS keeps running."
check_marker "Used blocks:    0"

echo "=== ALL LIVE QEMU & HOST TESTBENCH CHECKS PASSED ==="
