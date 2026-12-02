#include <stdarg.h>
#include "kernel.h"
#include "platform.h"

#define UART_DR   0x09000000u
#define UART_FR   0x09000018u
#define UART_TXFF (1u << 5)

int uart_getc_timeout(uint64_t timeout_us)
{
    uint64_t start = time_us();
    while (mmio_read32(UART_FR) & (1u << 4)) {
        if (timeout_us_elapsed(start, timeout_us))
            return -1;
    }
    return (int)(mmio_read32(UART_DR) & 0xffu);
}

void uart_putc(char c)
{
    while (mmio_read32(UART_FR) & UART_TXFF)
        ;
    mmio_write32(UART_DR, (unsigned char)c);
}

static void print_string(const char *text)
{
    while (*text)
        uart_putc(*text++);
}

static void print_number(uint64_t value, unsigned int base)
{
    static const char digits[] = "0123456789abcdef";
    char buffer[20];
    unsigned int count = 0;
    do {
        buffer[count++] = digits[value % base];
        value /= base;
    } while (value);
    while (count)
        uart_putc(buffer[--count]);
}

void kprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    while (*format) {
        if (*format != '%') {
            uart_putc(*format++);
            continue;
        }
        ++format;
        switch (*format) {
        case '\0':
            uart_putc('%');
            va_end(args);
            return;
        case '%': uart_putc('%'); break;
        case 's': print_string(va_arg(args, const char *)); break;
        case 'u': print_number(va_arg(args, unsigned int), 10); break;
        case 'x': print_number(va_arg(args, unsigned int), 16); break;
        case 'd': {
            int value = va_arg(args, int);
            if (value < 0)
                uart_putc('-');
            print_number(value < 0 ? 0u - (unsigned int)value : (unsigned int)value, 10);
            break;
        }
        case 'p':
            print_string("0x");
            print_number((uintptr_t)va_arg(args, void *), 16);
            break;
        default:
            uart_putc('%');
            uart_putc(*format);
        }
        ++format;
    }
    va_end(args);
}
