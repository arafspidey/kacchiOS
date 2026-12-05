/* Native Linux userspace test adapter. Not part of the kernel. */
#include "memory.h"
#include "serial.h"
extern int putchar(int);
void serial_putc(char c) { putchar((unsigned char)c); }
void serial_puts(const char *s) { while (*s) serial_putc(*s++); }
int main(void) {
    mem_init();
    int rc = mem_selftest();
    mem_print_stats();
    return rc != 0;
}
