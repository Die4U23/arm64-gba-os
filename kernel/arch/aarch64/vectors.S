.section .text.vectors,"ax"
.balign 2048
.global exception_vectors
.macro slot handler
    b \handler
    .balign 128
.endm
exception_vectors:
    // Current EL using SP0, then SPx, then lower EL AArch64 and AArch32.
    .rept 4
    slot sync_entry
    slot irq_entry
    slot unexpected_entry
    slot unexpected_entry
    .endr

.macro save_context
    sub sp, sp, #800
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    str x30, [sp, #240]
    mrs x0, elr_el1
    mrs x1, spsr_el1
    stp x0, x1, [sp, #248]
    mrs x0, fpcr
    mrs x1, fpsr
    stp x0, x1, [sp, #264]
    stp q0, q1, [sp, #288]
    stp q2, q3, [sp, #320]
    stp q4, q5, [sp, #352]
    stp q6, q7, [sp, #384]
    stp q8, q9, [sp, #416]
    stp q10, q11, [sp, #448]
    stp q12, q13, [sp, #480]
    stp q14, q15, [sp, #512]
    stp q16, q17, [sp, #544]
    stp q18, q19, [sp, #576]
    stp q20, q21, [sp, #608]
    stp q22, q23, [sp, #640]
    stp q24, q25, [sp, #672]
    stp q26, q27, [sp, #704]
    stp q28, q29, [sp, #736]
    stp q30, q31, [sp, #768]
.endm

irq_entry:
    save_context
    bl gic_handle_irq
    mov x0, sp
    mov x1, #0
    b pick_context
sync_entry:
    save_context
    mrs x0, esr_el1
    lsr x1, x0, #26
    cmp x1, #0x15
    b.ne handle_fault
    and x1, x0, #0xffff
    cmp x1, #0x31
    b.ne handle_fault
    mov x0, sp
    mov x1, #1
pick_context:
    bl sched_pick_frame
    mov sp, x0
    b restore_context
handle_fault:
    mrs x1, far_el1
    mrs x2, elr_el1
    bl sync_exception
    str x0, [sp, #248]
restore_context:
    ldp q0, q1, [sp, #288]
    ldp q2, q3, [sp, #320]
    ldp q4, q5, [sp, #352]
    ldp q6, q7, [sp, #384]
    ldp q8, q9, [sp, #416]
    ldp q10, q11, [sp, #448]
    ldp q12, q13, [sp, #480]
    ldp q14, q15, [sp, #512]
    ldp q16, q17, [sp, #544]
    ldp q18, q19, [sp, #576]
    ldp q20, q21, [sp, #608]
    ldp q22, q23, [sp, #640]
    ldp q24, q25, [sp, #672]
    ldp q26, q27, [sp, #704]
    ldp q28, q29, [sp, #736]
    ldp q30, q31, [sp, #768]
    ldp x0, x1, [sp, #264]
    msr fpcr, x0
    msr fpsr, x1
    ldp x0, x1, [sp, #248]
    msr elr_el1, x0
    msr spsr_el1, x1
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    ldr x30, [sp, #240]
    add sp, sp, #800
    eret

unexpected_entry:
    bl unexpected_exception
    b unexpected_entry

// T01 resumes at the exact instruction following this deliberate EL1 load.
.global test_fault_load, test_fault_resume
test_fault_load:
    ldr xzr, [x0]
test_fault_resume:
    ret

// T03 busy loop: two tasks keep distinct SIMD register patterns across timer IRQs.
.global busy_context_test
.type busy_context_test, %function
busy_context_test:
    dup v0.4s, w2
    dup v31.4s, w2
1:
    ldr w3, [x0]
    cbnz w3, 2f
    umov w3, v0.s[0]
    cmp w3, w2
    b.ne 3f
    umov w3, v31.s[3]
    cmp w3, w2
    b.ne 3f
    ldr w3, [x1]
    add w3, w3, #1
    str w3, [x1]
    b 1b
2:
    mov w0, #1
    ret
3:
    mov w0, #0
    ret
.size busy_context_test, . - busy_context_test
.section .note.GNU-stack,"",%progbits
