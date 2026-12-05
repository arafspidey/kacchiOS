/* context_switch.S - 32-bit x86 cooperative/preemptive context switch */

.section .text
.global context_switch

/*
 * void context_switch(uint32_t *old_esp, uint32_t new_esp)
 *
 * Saves EFLAGS and callee-saved registers (EBP, EBX, ESI, EDI) onto the
 * current stack, stores the resulting ESP into *old_esp (when old_esp != NULL),
 * switches ESP to new_esp, restores the next context's registers and EFLAGS,
 * and returns into the next process's saved instruction pointer.
 */
context_switch:
    movl 4(%esp), %eax          /* eax = old_esp */
    movl 8(%esp), %edx          /* edx = new_esp */

    pushfl
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi

    testl %eax, %eax
    jz .load_next
    movl %esp, (%eax)           /* *old_esp = current esp */

.load_next:
    movl %edx, %esp             /* esp = new_esp */

    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    popfl
    ret
