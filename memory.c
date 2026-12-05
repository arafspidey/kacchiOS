#include "memory.h"

#define ALIGNMENT 16u
#define BLOCK_FREE 0u
#define BLOCK_STACK 1u
#define BLOCK_HEAP 2u

typedef struct __attribute__((aligned(16))) block {
    size_t size;             /* payload bytes, excluding this header */
    struct block *next;      /* next physical block, in address order */
    int32_t pid;
    uint32_t kind;
} block_t;

/* This kernel is built for 32-bit x86; every payload must be 16-byte aligned. */
typedef char header_must_be_aligned[(sizeof(block_t) % ALIGNMENT == 0) ? 1 : -1];
#ifndef MEMORY_HOST_TEST
typedef char kernel_header_must_be_16_bytes[(sizeof(block_t) == ALIGNMENT) ? 1 : -1];
#endif

#ifdef MEMORY_HOST_TEST
static uint8_t test_pool[4u * 1024u * 1024u] __attribute__((aligned(16)));
#define POOL_START test_pool
#define POOL_END (test_pool + sizeof(test_pool))
#else
extern uint8_t __mem_pool_start[];
extern uint8_t __mem_pool_end[];
#define POOL_START __mem_pool_start
#define POOL_END __mem_pool_end
#endif

static block_t *head;
static size_t pool_bytes;

/* Single-core kernel: protect the list against a future timer interrupt.
 * Preserve the caller's interrupt state (boot begins with interrupts disabled). */
static uint32_t irq_save(void) {
#ifdef MEMORY_HOST_TEST
    return 0;
#else
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory", "cc");
    return flags;
#endif
}
static void irq_restore(uint32_t flags) {
#ifdef MEMORY_HOST_TEST
    (void)flags;
#else
    if (flags & (1u << 9)) __asm__ volatile ("sti" : : : "memory");
    else __asm__ volatile ("" : : : "memory");
#endif
}

void mem_init(void) {
    uint32_t flags = irq_save();
    if (!head) {
        pool_bytes = (size_t)((__UINTPTR_TYPE__)POOL_END - (__UINTPTR_TYPE__)POOL_START);
        head = (block_t *)POOL_START;
        head->size = pool_bytes - sizeof(block_t);
        head->next = NULL;
        head->pid = -1;
        head->kind = BLOCK_FREE;
    }
    irq_restore(flags);
}

static void *allocate(int32_t pid, size_t bytes, uint32_t kind) {
    if (pid < 0 || !bytes || bytes > (size_t)-1 - (ALIGNMENT - 1u)) return NULL;
    bytes = (bytes + ALIGNMENT - 1u) & ~(ALIGNMENT - 1u);
    uint32_t flags = irq_save();
    for (block_t *b = head; b; b = b->next) {
        if (b->kind != BLOCK_FREE || b->size < bytes) continue;
        /* Split only when there is room for another header and usable payload. */
        if (b->size - bytes >= sizeof(block_t) + ALIGNMENT) {
            block_t *rest = (block_t *)((uint8_t *)(b + 1) + bytes);
            rest->size = b->size - bytes - sizeof(block_t);
            rest->next = b->next;
            rest->pid = -1;
            rest->kind = BLOCK_FREE;
            b->next = rest;
            b->size = bytes;
        }
        b->kind = kind;
        b->pid = pid;
        void *result = b + 1;
        irq_restore(flags);
        return result;
    }
    irq_restore(flags);
    return NULL;
}

/* Only accept exact payload pointers from the list. Never dereference an
 * arbitrary user-supplied pointer or an assumed header before validating it. */
static block_t *find_owned(int32_t pid, const void *ptr, uint32_t kind) {
    if (!ptr || pid < 0) return NULL;
    for (block_t *b = head; b; b = b->next)
        if ((const void *)(b + 1) == ptr && b->kind == kind && b->pid == pid)
            return b;
    return NULL;
}

static void mark_free(block_t *b) {
    b->kind = BLOCK_FREE;
    b->pid = -1;
}

/* Merge physically adjacent free blocks, recovering header space as well. */
static void coalesce(void) {
    block_t *b = head;
    while (b && b->next) {
        block_t *n = b->next;
        if (b->kind == BLOCK_FREE && n->kind == BLOCK_FREE &&
            (uint8_t *)(b + 1) + b->size == (uint8_t *)n) {
            b->size += sizeof(block_t) + n->size;
            b->next = n->next;
        } else b = n;
    }
}

static int release(int32_t pid, void *ptr, uint32_t kind) {
    uint32_t flags = irq_save();
    block_t *b = find_owned(pid, ptr, kind);
    if (b) {
        mark_free(b);
        coalesce();
    }
    irq_restore(flags);
    return b != NULL;  /* 1 = success, 0 = invalid pointer/owner/type */
}

void *stack_alloc(int32_t pid, size_t bytes) {
    return allocate(pid, bytes, BLOCK_STACK);
}
void *stack_top(int32_t pid, const void *base) {
    uint32_t flags = irq_save();
    block_t *b = find_owned(pid, base, BLOCK_STACK);
    void *top = b ? (uint8_t *)(b + 1) + b->size : NULL;
    irq_restore(flags);
    return top;
}
int stack_free(int32_t pid, void *base) {
    return release(pid, base, BLOCK_STACK);
}
void *heap_alloc(int32_t pid, size_t bytes) {
    return allocate(pid, bytes, BLOCK_HEAP);
}
int heap_free(int32_t pid, void *ptr) {
    return release(pid, ptr, BLOCK_HEAP);
}

static size_t reclaim(int32_t pid, int include_stack) {
    if (pid < 0) return 0;
    uint32_t flags = irq_save();
    size_t count = 0;
    for (block_t *b = head; b; b = b->next) {
        if (b->pid == pid && (b->kind == BLOCK_HEAP ||
                            (include_stack && b->kind == BLOCK_STACK))) {
            mark_free(b);
            ++count;
        }
    }
    if (count) coalesce();
    irq_restore(flags);
    return count;
}
size_t heap_free_all(int32_t pid) { return reclaim(pid, 0); }
size_t mem_reclaim_process(int32_t pid) { return reclaim(pid, 1); }

void mem_get_stats(mem_stats_t *s) {
    if (!s) return;
    uint32_t flags = irq_save();
    s->pool_bytes = pool_bytes;
    s->free_bytes = s->largest_free = s->used_bytes = s->metadata_bytes = 0;
    s->free_blocks = s->used_blocks = 0;
    for (block_t *b = head; b; b = b->next) {
        s->metadata_bytes += sizeof(block_t);
        if (b->kind == BLOCK_FREE) {
            s->free_bytes += b->size;
            if (b->size > s->largest_free) s->largest_free = b->size;
            ++s->free_blocks;
        } else {
            s->used_bytes += b->size;
            ++s->used_blocks;
        }
    }
    irq_restore(flags);
}
