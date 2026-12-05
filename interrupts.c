/* interrupts.c - GDT, IDT and 8259 PIC setup
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 *
 *   1. GDT: flat 4 GB kernel code and data segments.
 *   2. IDT: vectors 0-31 = CPU exceptions, vector 32 = timer (IRQ0).
 *   3. PIC: remapped so hardware IRQs do not collide with CPU exceptions.
 */
#include "interrupts.h"
#include "io.h"
#include "serial.h"
#include "process.h"
#include "scheduler.h"

/* ----------------------------------------------------------------- GDT --- */
struct gdt_entry {
    uint16_t limit_lo;
    uint16_t base_lo;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  gran;
    uint8_t  base_hi;
} __attribute__((packed));

struct table_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct gdt_entry gdt[3];
static struct table_ptr gdtp;

static void gdt_set(int i, uint8_t access, uint8_t gran) {
    gdt[i].limit_lo = (gran != 0) ? 0xFFFF : 0;   /* 0xFFFFF x 4 KB = 4 GB */
    gdt[i].base_lo  = 0;
    gdt[i].base_mid = 0;
    gdt[i].access   = access;
    gdt[i].gran     = gran;                        /* 0xCF: 4 KB pages, 32-bit */
    gdt[i].base_hi  = 0;
}

/* ----------------------------------------------------------------- IDT --- */
struct idt_entry {
    uint16_t base_lo;
    uint16_t sel;      /* code segment selector                       */
    uint8_t  zero;
    uint8_t  flags;    /* 0x8E = present, ring 0, 32-bit interrupt gate */
    uint16_t base_hi;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct table_ptr idtp;

static void idt_set(int n, uint32_t handler) {
    idt[n].base_lo = handler & 0xFFFF;
    idt[n].base_hi = (handler >> 16) & 0xFFFF;
    idt[n].sel     = 0x08;
    idt[n].zero    = 0;
    idt[n].flags   = 0x8E;
}

/* Defined in isr.S */
extern void gdt_flush(uint32_t gdt_ptr);
extern void idt_load(uint32_t idt_ptr);
extern uint32_t isr_table[32];
extern void irq0_stub(void);

/* ----------------------------------------------------------------- PIC --- */
#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1

static void pic_remap(void) {
    outb(PIC1_CMD, 0x11);  outb(PIC2_CMD, 0x11);    /* start init sequence    */
    outb(PIC1_DATA, IRQ_BASE);                      /* master: IRQ0-7  -> 32  */
    outb(PIC2_DATA, IRQ_BASE + 8);                  /* slave:  IRQ8-15 -> 40  */
    outb(PIC1_DATA, 0x04); outb(PIC2_DATA, 0x02);   /* master/slave wiring    */
    outb(PIC1_DATA, 0x01); outb(PIC2_DATA, 0x01);   /* 8086 mode              */
    outb(PIC1_DATA, 0xFF); outb(PIC2_DATA, 0xFF);   /* mask every IRQ for now */
}

void irq_unmask(int irq) {
    uint16_t port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
    outb(port, inb(port) & ~(1 << (irq % 8)));
}

void pic_send_eoi(int irq) {
    if (irq >= 8) {
        outb(PIC2_CMD, 0x20);
    }
    outb(PIC1_CMD, 0x20);
}

/* ----------------------------------------------------------- exceptions --- */
struct regs {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;   /* pusha          */
    uint32_t int_no, err_code;                          /* pushed by stub */
    uint32_t eip, cs, eflags;                           /* pushed by CPU  */
};

static void print_num(uint32_t n) {
    char buf[12];
    int i = 0;
    do { buf[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) serial_putc(buf[--i]);
}

/* Called from isr_common in isr.S. A faulty process is killed and the
 * scheduler picks another one; a fault in the null process halts the OS. */
void exception_handler(struct regs *r) {
    int pid = get_current();

    serial_puts("\n*** CPU exception ");
    print_num(r->int_no);
    serial_puts(" in process ");
    if (pid >= 0) {
        print_num((uint32_t)pid);
    } else {
        serial_puts("?");
    }
    serial_puts("\n");

    if (pid > 0) {
        serial_puts("*** Process terminated, kacchiOS keeps running.\n");
        terminate_process(pid);
        schedule();                    /* switches away, never returns */
    }
    serial_puts("*** Kernel fault - system halted.\n");
    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}

/* ----------------------------------------------------------------- init --- */
void interrupts_init(void) {
    gdt_set(0, 0, 0);                  /* null descriptor        */
    gdt_set(1, 0x9A, 0xCF);            /* 0x08: kernel code      */
    gdt_set(2, 0x92, 0xCF);            /* 0x10: kernel data      */
    gdtp.limit = sizeof(gdt) - 1;
    gdtp.base  = (uint32_t)&gdt;
    gdt_flush((uint32_t)&gdtp);

    for (int i = 0; i < 32; i++) {
        idt_set(i, isr_table[i]);
    }
    idt_set(IRQ_BASE + IRQ_TIMER, (uint32_t)irq0_stub);
    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (uint32_t)&idt;
    idt_load((uint32_t)&idtp);

    pic_remap();
}
