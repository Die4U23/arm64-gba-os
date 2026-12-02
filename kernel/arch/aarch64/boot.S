.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
    msr daifset, #0xf
    mrs x1, CurrentEL
    cmp x1, #4
    b.eq .Lel1
    cmp x1, #8
    b.ne 3f
    // Optional EL2 entry: permit EL1 physical timer access and return to EL1h.
    mov x1, #(1 << 31)
    msr hcr_el2, x1
    msr cptr_el2, xzr
    mov x1, #3
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr
    adr x1, .Lel1
    msr elr_el2, x1
    mov x1, #0x3c5
    msr spsr_el2, x1
    eret
.Lel1:
    msr spsel, #1
    mrs x1, cpacr_el1
    orr x1, x1, #(3 << 20)
    msr cpacr_el1, x1
    isb
    ldr x1, =__stack_top
    mov sp, x1
    ldr x1, =__bss_start
    ldr x2, =__bss_end
1:
    cmp x1, x2
    b.hs 2f
    stp xzr, xzr, [x1], #16
    b 1b
2:
    // x0 still contains the value supplied by the boot loader.
    bl kmain
3:
    wfe
    b 3b
.size _start, . - _start
.section .note.GNU-stack,"",%progbits
