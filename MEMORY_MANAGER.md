# kacchiOS memory manager

This extension is based on the supplied kacchiOS source. It implements the memory manager only; the original null process is retained. Process creation, termination state changes and context switching must be implemented by the other team members.

## Run in Ubuntu WSL

From the extracted project directory:

```sh
sudo apt update
sudo apt install -y build-essential gcc-multilib qemu-system-x86
make clean
make
make run
```

At the `kacchiOS>` prompt type `memtest` to run 16 checks, and `memstat` to view memory usage. Other text is echoed as before. `memtest` requires the allocator to be idle. To stop the original `make run` QEMU configuration, press Ctrl+C in the WSL terminal (or stop QEMU from another terminal). For QEMU's Ctrl+A, X escape sequence instead, run `qemu-system-i386 -kernel kernel.elf -m 64M -nographic`.

Optional native host test (does not require QEMU):

```sh
sh tests/run_host_tests.sh
```

## What changed

- `memory.c`: allocation, release, PID ownership, alignment, first fit, splitting, coalescing, statistics and interrupt-state preservation.
- `memory.h`: interface shared with process manager and scheduler.
- `memory_test.c`: console statistics and self-test.
- `link.ld`: reserves a 4 MiB region after `__kernel_end`; the original QEMU configuration provides 64 MiB of RAM. No dynamic RAM detection is attempted. The 16 KiB boot/null-process stack is outside this region.
- `kernel.c`: initializes memory manager and handles `memtest` and `memstat`.
- `Makefile`: builds the new sources; disables PIE for the bare-metal build.
- `boot.S`: explicitly clears the direction flag before clearing BSS.
- `tests/`: native test runner and recorded output.

## Internal structure

Each block has a header containing the payload size, the next physical block pointer, the owning PID and a kind (free, stack, heap). In the 32-bit kernel the header takes 16 bytes. Initially the pool is one free block of 4,194,288 usable bytes (4 MiB minus 16 bytes). Allocation rounds the request up to a multiple of 16 bytes, scans the list for the first suitable free block, and splits it if the remainder can hold a header plus at least 16 payload bytes. Release checks exact pointer, owner and allocation type before marking the block free and merging adjacent free blocks. The list contains all blocks, including allocated blocks, in address order. Allocation and pointer validation are O(number of blocks); bulk reclamation and coalescing are also linear. Alignment and unsplittable remainders may create internal fragmentation. Coalescing reduces but cannot eliminate external fragmentation. These are optimization techniques, not evidence that this design is faster than all other allocators.

## Interface for teammates

Process creation (illustrative pseudocode, not a complete process manager):

```c
void *base = stack_alloc(pid, 4096);
if (!base) {
    /* Roll back process creation and report out-of-memory. */
} else {
    void *top = stack_top(pid, base);
    /* Store base and size in the PCB. Build the initial context downward
       from top, according to the scheduler's assembly and calling convention.
       Store the resulting saved ESP separately in the PCB. */
}
```

On x86 the stack grows toward lower addresses. `base` is the allocation handle; `top` is the initial upper boundary (one past the usable stack). Never pass `top` or the saved ESP to `stack_free`. A 4 KiB stack is an example, not a guaranteed size for every workload.

Heap request:

```c
void *buffer = heap_alloc(pid, 100);
if (buffer != NULL) {
    /* Use up to 100 requested bytes. */
    heap_free(pid, buffer);
}
```

On process termination:

1. Mark the process TERMINATED and remove it from the ready queue as appropriate.
2. If it is the running process, switch to another valid stack first. Context switch code must not save into or otherwise access the old stack after reclamation.
3. From the new process or a dedicated scheduler/reaper stack, invoke `mem_reclaim_process(old_pid)` before making that PID available for reuse. This releases all remaining heap and stack blocks owned by the process. A process that never ran or is already safely off its stack can be reclaimed directly.

`heap_free_all(pid)` frees heap allocations only. `stack_free(pid, base)` and `heap_free(pid, ptr)` return 1 for success or 0 for rejection. `mem_reclaim_process` and `heap_free_all` return the number of blocks released. `mem_get_stats` copies a consistent snapshot. The allocator does not free the original boot stack; it was never allocated from the pool. The process manager should ensure valid PIDs and must not allow arbitrary processes to impersonate other PIDs.

## Verification and limitations

- The supplied 32-bit kernel was rebuilt successfully with GCC and GNU ld; the ELF contains the reserved memory segment. The original linker layout still produces a warning about an RWX kernel segment.
- The native userspace test passed 16 checks. Its pointer width is 64 bits on the test host, so its aligned block header is 32 bytes instead of the kernel's 16. It uses the same allocation logic but a host array and disables privileged interrupt instructions. See `tests/host_test_results.txt`.
- QEMU was not installed in the build environment, so actual guest boot and serial commands have not been verified here. Run them in WSL.
- Actual scheduling and process termination are not tested; the self-test simulates ownership using test PIDs. It tests reclamation, not a real context switch.
- This is a single-core shared-address-space kernel allocator, not virtual memory or process memory protection. It cannot stop an invalid write or stack overflow from corrupting another allocation. Interrupt masking is not sufficient for multicore synchronization. No stale-pointer detection after the same address is allocated again, automatic zeroing or dynamic Multiboot memory-map discovery is provided.
