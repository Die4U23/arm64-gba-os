#include "kernel.h"

_Noreturn void psci_system_off(void)
{
    register uint64_t function __asm__("x0") = 0x84000008u;
    __asm__ volatile("dsb sy\n\thvc #0" : "+r"(function) : : "memory");
    kprintf("ERROR PSCI SYSTEM_OFF returned %d\n", (int)function);
    for (;;)
        __asm__ volatile("wfe");
}
