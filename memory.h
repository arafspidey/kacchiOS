#ifndef MEMORY_H
#define MEMORY_H
#include "types.h"

/* Initialize once before creating processes. PID values must be nonnegative. */
void mem_init(void);

/* Stack base is the allocation handle. x86 stacks grow downward from stack_top. */
void *stack_alloc(int32_t pid, size_t bytes);
void *stack_top(int32_t pid, const void *base);
int stack_free(int32_t pid, void *base);

/* Heap pointers are directly usable by the owning process. */
void *heap_alloc(int32_t pid, size_t bytes);
int heap_free(int32_t pid, void *ptr);
size_t heap_free_all(int32_t pid);

/* Call ONLY after the CPU has switched away from the terminating process's stack.
 * Returns number of blocks reclaimed (stack and heap). */
size_t mem_reclaim_process(int32_t pid);

typedef struct {
    size_t pool_bytes;
    size_t free_bytes;
    size_t largest_free;
    size_t used_bytes;
    size_t metadata_bytes;
    uint32_t free_blocks;
    uint32_t used_blocks;
} mem_stats_t;

void mem_get_stats(mem_stats_t *stats);
void mem_print_stats(void);
int mem_selftest(void);
#endif
