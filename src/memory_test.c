#include "memory.h"
#include "serial.h"

static void print_uint(uint32_t n) {
    char buf[10];
    int i = 0;
    do { buf[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) serial_putc(buf[--i]);
}
static void stat_line(const char *name, uint32_t n) {
    serial_puts(name); print_uint(n); serial_puts("\n");
}
void mem_print_stats(void) {
    mem_stats_t s;
    mem_get_stats(&s);
    stat_line("Pool bytes:     ", s.pool_bytes);
    stat_line("Free payload:   ", s.free_bytes);
    stat_line("Used payload:   ", s.used_bytes);
    stat_line("Metadata bytes: ", s.metadata_bytes);
    stat_line("Largest free:   ", s.largest_free);
    stat_line("Free blocks:    ", s.free_blocks);
    stat_line("Used blocks:    ", s.used_blocks);
}

static void check(int condition, const char *label, int *failures) {
    serial_puts(condition ? "PASS: " : "FAIL: ");
    serial_puts(label); serial_puts("\n");
    if (!condition) ++*failures;
}

/* Standalone test: use only before integrating real processes, or when these
 * test PIDs are reserved and the allocator is otherwise idle. */
int mem_selftest(void) {
    const int32_t p1 = 1001, p2 = 1002;
    int failures = 0;
    mem_stats_t before, after, mid;
    mem_get_stats(&before);
    if (before.used_blocks || !before.free_bytes) {
        serial_puts("Self-test requires initialized, idle allocator.\n");
        return 1;
    }
    void *s1 = stack_alloc(p1, 4096);
    void *s2 = stack_alloc(p2, 4096);
    void *top1 = stack_top(p1, s1);
    void *top2 = stack_top(p2, s2);
    check(s1 && s2 && top1 && top2, "stack allocation", &failures);
    check(s1 && s2 && (__UINTPTR_TYPE__)top1 >= (__UINTPTR_TYPE__)s1 + 4096 &&
          (__UINTPTR_TYPE__)top2 >= (__UINTPTR_TYPE__)s2 + 4096 &&
          ((__UINTPTR_TYPE__)top1 <= (__UINTPTR_TYPE__)s2 || (__UINTPTR_TYPE__)top2 <= (__UINTPTR_TYPE__)s1),
          "non-overlapping stacks and valid stack tops", &failures);
    check(s1 && top1 && !((__UINTPTR_TYPE__)s1 & 15u) && !((__UINTPTR_TYPE__)top1 & 15u),
          "16-byte stack alignment", &failures);
    uint8_t *a = heap_alloc(p1, 100);
    uint8_t *b = heap_alloc(p1, 300);
    uint8_t *c = heap_alloc(p2, 64);
    check(a && b && c && !((__UINTPTR_TYPE__)a & 15u), "heap allocation and alignment", &failures);
    if (a && b && c) {
        for (size_t i = 0; i < 100; ++i) a[i] = 0xA5;
        for (size_t i = 0; i < 300; ++i) b[i] = 0x5A;
        for (size_t i = 0; i < 64; ++i) c[i] = 0x33;
        int intact = 1;
        for (size_t i = 0; i < 100; ++i) if (a[i] != 0xA5) intact = 0;
        for (size_t i = 0; i < 300; ++i) if (b[i] != 0x5A) intact = 0;
        for (size_t i = 0; i < 64; ++i) if (c[i] != 0x33) intact = 0;
        check(intact, "heap payload read/write and isolation by non-overlap", &failures);
    } else check(0, "heap payload read/write", &failures);
    check(a && !heap_free(p2, a) && !heap_free(p1, a + 1) &&
          !stack_free(p1, a) && !heap_free(p1, s1),
          "wrong owner, interior pointer and wrong allocation type rejected", &failures);
    check(!heap_alloc(p1, 0) && !heap_alloc(p1, (size_t)-1) &&
          !heap_alloc(-1, 16) && !heap_alloc(p1, before.pool_bytes),
          "zero, overflow, invalid PID and out-of-memory rejected", &failures);
    check(a && heap_free(p1, a), "heap deallocation", &failures);
    check(!heap_free(p1, a), "double free rejected before address reuse", &failures);
    void *reuse = heap_alloc(p1, 32);
    check(reuse && reuse == a, "first-fit reuse of freed memory", &failures);
    mem_get_stats(&mid);
    check(mid.free_blocks >= 2 && mid.used_blocks == 5,
          "block splitting preserves free remainder", &failures);
    check(s2 && stack_free(p2, s2), "stack deallocation", &failures);
    check(heap_free_all(p1) == 2 && stack_top(p1, s1) == top1,
          "heap cleanup leaves process stack allocated", &failures);
    check(mem_reclaim_process(p1) == 1 && mem_reclaim_process(p2) == 1,
          "termination cleanup reclaims remaining owned blocks", &failures);
    /* Clean up even if a prior check failed. */
    mem_reclaim_process(p1);
    mem_reclaim_process(p2);
    mem_get_stats(&after);
    check(after.free_bytes == before.free_bytes && after.free_blocks == 1 &&
          after.used_blocks == 0 && after.largest_free == before.largest_free,
          "coalescing restores the entire free pool", &failures);
    check(after.pool_bytes == after.free_bytes + after.used_bytes + after.metadata_bytes,
          "memory accounting", &failures);
    serial_puts("Self-test failures: "); print_uint((uint32_t)failures); serial_puts("\n");
    return failures;
}
