/* isr.S - Low-level interrupt entry points
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 *
 * The CPU jumps here when an interrupt happens. Each stub saves the
 * general-purpose registers (pusha), calls a C handler, restores them
 * (popa) and returns with iret, which also restores EIP, CS and EFLAGS.
 */

.section .text

/* ---- void gdt_flush(uint32_t gdt_ptr): load GDT and reload segments ---- */
.global gdt_flush
gdt_flush:
    movl 4(%esp), %eax
    lgdt (%eax)
    movw $0x10, %ax            /* 0x10 = kernel data segment */
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    ljmp $0x08, $1f            /* far jump reloads CS = kernel code */
1:
    ret

/* ---- void idt_load(uint32_t idt_ptr) ---- */
.global idt_load
idt_load:
    movl 4(%esp), %eax
    lidt (%eax)
    ret

/* ---- CPU exceptions 0-31 ----
 * Some exceptions push an error code and some do not. A dummy 0 is pushed
 * for the others so that the C handler always sees the same layout.
 */
.macro ISR_NOERR num
isr\num:
    pushl $0
    pushl $\num
    jmp isr_common
.endm

.macro ISR_ERR num
isr\num:
    pushl $\num
    jmp isr_common
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

isr_common:
    pusha
    cld
    pushl %esp                 /* argument: pointer to the saved registers */
    call exception_handler
    addl $4, %esp
    popa
    addl $8, %esp              /* drop interrupt number + error code */
    iret

.section .data
.global isr_table
isr_table:
    .long isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7
    .long isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15
    .long isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    .long isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31

.section .text

/* ---- IRQ0: PIT timer (vector 32) ----
 * timer_handler() may call schedule(), which may switch to another process.
 * That is safe: this process's registers stay on its own stack, and when it
 * is scheduled again it returns here and finishes the iret.
 */
.global irq0_stub
irq0_stub:
    pusha
    cld
    call timer_handler
    popa
    iret

.section .note.GNU-stack,"",@progbits
