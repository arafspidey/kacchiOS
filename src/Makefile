# Makefile for kacchiOS (Build, Configurable Scheduler Flags, Tests & Packaging)

CC      ?= gcc
LD      ?= ld
AS      ?= as
QEMU    ?= qemu-system-i386
HOST_CC ?= gcc
PYTHON  ?= python3

# Configurable scheduler defaults (override via: make TIME_QUANTUM=6 AGING_THRESHOLD=3)
TIME_QUANTUM    ?= 4
AGING_ENABLED   ?= 1
AGING_THRESHOLD ?= 5
AGING_BOOST     ?= 1

# Submission archive name (matches Project Implementation Plan Page 2)
PACKAGE_NAME ?= Series_XX_Section_X_Group_XX_kacchiOS

SCHED_DEFS = -DTIME_QUANTUM=$(TIME_QUANTUM) \
             -DAGING_ENABLED=$(AGING_ENABLED) \
             -DAGING_THRESHOLD=$(AGING_THRESHOLD) \
             -DAGING_BOOST=$(AGING_BOOST)

CFLAGS = -m32 -ffreestanding -fno-pie -O2 -Wall -Wextra -nostdinc \
         -fno-builtin -fno-stack-protector -I. $(SCHED_DEFS)
ASFLAGS = --32
LDFLAGS = -m elf_i386

HEADERS = types.h io.h serial.h string.h memory.h process.h scheduler.h \
          interrupts.h timer.h
OBJS    = boot.o context_switch.o kernel.o serial.o string.o process.o memory.o \
          memory_test.o scheduler.o interrupts.o isr.o timer.o

HOST_TEST_BIN = tests/test_scheduler
ifeq ($(OS),Windows_NT)
  RUN_HOST_TEST = tests\test_scheduler.exe
else
  RUN_HOST_TEST = ./$(HOST_TEST_BIN)
endif

all: kernel.elf

kernel.elf: $(OBJS) link.ld
	$(LD) $(LDFLAGS) -T link.ld -o $@ $(OBJS)

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.S
	$(AS) $(ASFLAGS) $< -o $@

run: kernel.elf
	$(QEMU) -kernel kernel.elf -m 64M -serial stdio -display none

run-vga: kernel.elf
	$(QEMU) -kernel kernel.elf -m 64M -serial mon:stdio

debug: kernel.elf
	$(QEMU) -kernel kernel.elf -m 64M -serial stdio -display none -s -S &
	@echo "Waiting for GDB connection on port 1234..."
	@echo "In another terminal run: gdb -ex 'target remote localhost:1234' -ex 'symbol-file kernel.elf'"

test-scheduler: tests/test_scheduler.c scheduler.c scheduler.h process.c process.h string.c string.h types.h
	$(HOST_CC) -Wall -Wextra -Werror -fno-builtin -I. -DSCHEDULER_HOST_TEST $(SCHED_DEFS) -c scheduler.c -o tests/scheduler_host.o
	$(HOST_CC) -Wall -Wextra -Werror -fno-builtin -I. -DSCHEDULER_HOST_TEST $(SCHED_DEFS) -c tests/test_scheduler.c -o tests/test_scheduler.o
	$(HOST_CC) -Wall -Wextra -fno-builtin -I. -Wno-int-conversion -c process.c -o tests/process_host.o
	$(HOST_CC) -Wall -Wextra -Werror -fno-builtin -I. -c string.c -o tests/string_host.o
	$(HOST_CC) tests/scheduler_host.o tests/test_scheduler.o tests/process_host.o tests/string_host.o -o $(HOST_TEST_BIN)
	$(RUN_HOST_TEST)

package:
	$(PYTHON) -c "import os, shutil, zipfile; \
dist_root = os.path.join('dist', 'kacchiOS'); \
shutil.rmtree(dist_root, ignore_errors=True); \
src_dir = os.path.join(dist_root, 'src'); \
docs_dir = os.path.join(dist_root, 'docs'); \
video_dir = os.path.join(dist_root, 'video'); \
os.makedirs(src_dir, exist_ok=True); \
os.makedirs(docs_dir, exist_ok=True); \
os.makedirs(video_dir, exist_ok=True); \
[shutil.copy2(f, os.path.join(src_dir, f)) for f in sorted(os.listdir('.')) if os.path.isfile(f) and (f.endswith(('.c', '.h', '.S')) or f in ('link.ld', 'Makefile'))]; \
req_pdfs = ['Checklist.pdf', 'Project_Report.pdf', 'Individual_Contribution.pdf']; \
[shutil.copy2(os.path.join('docs', p), os.path.join(docs_dir, p)) for p in req_pdfs if os.path.isfile(os.path.join('docs', p))]; \
[print('REMINDER: Missing docs/' + p) for p in req_pdfs if not os.path.isfile(os.path.join('docs', p))]; \
vid = os.path.join('video', 'Demo_Video.mp4'); \
(shutil.copy2(vid, os.path.join(video_dir, 'Demo_Video.mp4')) if os.path.isfile(vid) else print('REMINDER: Missing video/Demo_Video.mp4')); \
zip_path = os.path.join('dist', '$(PACKAGE_NAME).zip'); \
zf = zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED); \
[zf.write(os.path.join(r, fn), os.path.relpath(os.path.join(r, fn), 'dist')) for r, _, fs in os.walk(dist_root) for fn in fs]; \
zf.close(); \
print('Created package:', zip_path)"

clean:
ifeq ($(OS),Windows_NT)
	$(PYTHON) -c "import os, shutil, glob; [os.remove(f) for p in ('*.o','kernel.elf','tests/*.o','tests/test_scheduler','tests/test_scheduler.exe') for f in glob.glob(p) if os.path.exists(f)]; shutil.rmtree('dist', ignore_errors=True)"
else
	rm -f *.o kernel.elf tests/*.o $(HOST_TEST_BIN) $(HOST_TEST_BIN).exe
	rm -rf dist
endif

help:
	@echo "kacchiOS Makefile targets:"
	@echo "  all            Build kernel.elf (default)"
	@echo "  run            Boot kernel.elf in QEMU (serial stdio)"
	@echo "  run-vga        Boot kernel.elf in QEMU with VGA window"
	@echo "  debug          Boot kernel.elf in QEMU waiting for GDB on :1234"
	@echo "  test-scheduler Build and run host unit tests for scheduler & aging"
	@echo "  package        Stage src/, docs/, video/ into dist/$(PACKAGE_NAME).zip"
	@echo "  clean          Remove build, test, and package artifacts"
	@echo ""
	@echo "Configurable scheduler variables (current values):"
	@echo "  TIME_QUANTUM=$(TIME_QUANTUM)  AGING_ENABLED=$(AGING_ENABLED)  AGING_THRESHOLD=$(AGING_THRESHOLD)  AGING_BOOST=$(AGING_BOOST)"
	@echo "  Example: make TIME_QUANTUM=8 AGING_THRESHOLD=4"

.PHONY: all run run-vga debug test-scheduler package clean help
