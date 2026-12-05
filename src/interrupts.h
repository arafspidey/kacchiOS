/* interrupts.h - GDT, IDT, PIC and interrupt on/off helpers
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 *
 * The original kacchiOS runs with interrupts off. Pre-emptive Round Robin
 * needs a timer interrupt, so this module installs the CPU tables that
 * make interrupts possible.
 */
#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include "types.h"

/* After remapping the PIC, hardware IRQ n arrives on vector IRQ_BASE + n */
#define IRQ_BASE   32
#define IRQ_TIMER  0               /* PIT timer -> vector 32 */

void interrupts_init(void);        /* load GDT + IDT, remap PIC (all IRQs masked) */
void irq_unmask(int irq);          /* let one hardware IRQ through the PIC        */
void pic_send_eoi(int irq);        /* "end of interrupt" to the PIC               */

/* Critical sections (single CPU: interrupts off == nobody else can run).
 * irq_disable() returns the old EFLAGS so sections can be nested:
 *
 *     uint32_t flags = irq_disable();
 *     ... touch shared scheduler data ...
 *     irq_restore(flags);
 */
static inline uint32_t irq_disable(void) {
    uint32_t flags;
    __asm__ volatile ("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(uint32_t flags) {
    __asm__ volatile ("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
}

static inline void irq_enable(void) {
    __asm__ volatile ("sti" : : : "memory");
}

#endif
