/* timer.c - PIT (8253/8254) timer driver
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 *
 * The PIT is fed by a 1.193182 MHz clock. Writing a divisor to channel 0
 * makes it raise IRQ0 `hz` times per second. Every interrupt is one tick;
 * the scheduler counts ticks to know when a time quantum is used up.
 */
#include "timer.h"
#include "io.h"
#include "interrupts.h"
#include "scheduler.h"

#define PIT_CLOCK    1193182
#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43

static volatile uint32_t ticks = 0;

void timer_init(uint32_t hz) {
    uint32_t divisor = PIT_CLOCK / hz;
    outb(PIT_COMMAND, 0x36);                   /* channel 0, lo/hi byte, mode 3 */
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, (divisor >> 8) & 0xFF);
    irq_unmask(IRQ_TIMER);
}

uint32_t timer_ticks(void) {
    return ticks;
}

void timer_wait(uint32_t n) {
    uint32_t start = ticks;
    while (ticks - start < n) {
        uint32_t flags;
        __asm__ volatile ("pushfl\n\tpopl %0" : "=r"(flags) : : "memory");
        if (flags & 0x200u) {
            __asm__ volatile ("hlt");
        } else {
            __asm__ volatile ("pause");
        }
    }
}

/* Called from irq0_stub (isr.S) with interrupts disabled */
void timer_handler(void) {
    ticks++;
    /* EOI first: if scheduler_tick() switches to another process we may not
     * come back here for a while, and the PIC must keep sending ticks. */
    pic_send_eoi(IRQ_TIMER);
    scheduler_tick();
}
