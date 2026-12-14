// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Entry and exception vectors of the bare-metal demo.
//
// QEMU's virt board starts a bare ELF at EL1, or at EL2 with virtualization=on: EL2 lets EL1 use the physical
// counter and timer, zeroes the virtual offset, enables the GICv3 system registers for EL1 (when the CPU has them)
// and drops to EL1. EL3 (secure=on) is not supported: the demo runs in the Non-secure world and has no Secure
// firmware to hand the interrupts over. EL1 enables the FPU, installs the vectors, clears .bss, runs the global
// constructors and calls kmain(boot_el).

    .section .text.boot, "ax"
    .global _start
_start:
    mrs     x0, mpidr_el1
    and     x0, x0, #0xff
    cbz     x0, 1f
0:  wfe                                 // Only CPU 0 runs the demo.
    b       0b
1:  ldr     x0, =__stack_top
    mov     sp, x0
    mrs     x19, CurrentEL
    lsr     x19, x19, #2                // x19: the level QEMU started us at, for kmain.
    cmp     x19, #3
    b.eq    unsupported_el3
    cmp     x19, #2
    b.ne    el1_start

    // EL2: EL1 is AArch64 (HCR_EL2.RW) and takes its own interrupts.
    mov     x0, #(1 << 31)
    msr     hcr_el2, x0
    mrs     x0, cnthctl_el2             // EL1PCTEN, EL1PCEN: EL1 may use the physical counter and timer.
    orr     x0, x0, #3
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr
    mrs     x0, id_aa64pfr0_el1         // GIC system registers (GICv3): enable them for EL1.
    ubfx    x0, x0, #24, #4
    cbz     x0, 2f
    mov     x0, #((1 << 3) | (1 << 0))  // ICC_SRE_EL2: Enable, SRE
    msr     S3_4_C12_C9_5, x0
    isb
2:  ldr     x0, =__stack_top
    msr     sp_el1, x0
    adr     x0, el1_start
    msr     elr_el2, x0
    mov     x0, #0x3c5                  // EL1h, DAIF masked
    msr     spsr_el2, x0
    isb
    eret

el1_start:
    mov     x0, #(3 << 20)              // CPACR_EL1.FPEN: no FP/SIMD traps.
    msr     cpacr_el1, x0
    adr     x0, vectors
    msr     vbar_el1, x0
    isb
    ldr     x0, =__bss_start
    ldr     x1, =__bss_end
3:  cmp     x0, x1
    b.hs    4f
    str     xzr, [x0], #8
    b       3b
4:  bl      run_init_array
    mov     x0, x19
    bl      kmain
5:  wfi
    b       5b

unsupported_el3:
    bl      boot_at_el3
6:  wfi
    b       6b

// The IRQ entry: everything a call may change, the vector registers whole (the interrupted code may hold live data
// in any of them), then irq_entry(), then back.
    .text
.macro save_all
    sub     sp, sp, #(22 * 8 + 32 * 16 + 16)
    stp     x0, x1, [sp, #(0 * 8)]
    stp     x2, x3, [sp, #(2 * 8)]
    stp     x4, x5, [sp, #(4 * 8)]
    stp     x6, x7, [sp, #(6 * 8)]
    stp     x8, x9, [sp, #(8 * 8)]
    stp     x10, x11, [sp, #(10 * 8)]
    stp     x12, x13, [sp, #(12 * 8)]
    stp     x14, x15, [sp, #(14 * 8)]
    stp     x16, x17, [sp, #(16 * 8)]
    stp     x18, x29, [sp, #(18 * 8)]
    str     x30, [sp, #(20 * 8)]
    add     x0, sp, #(22 * 8)
    stp     q0, q1, [x0, #(0 * 32)]
    stp     q2, q3, [x0, #(1 * 32)]
    stp     q4, q5, [x0, #(2 * 32)]
    stp     q6, q7, [x0, #(3 * 32)]
    stp     q8, q9, [x0, #(4 * 32)]
    stp     q10, q11, [x0, #(5 * 32)]
    stp     q12, q13, [x0, #(6 * 32)]
    stp     q14, q15, [x0, #(7 * 32)]
    stp     q16, q17, [x0, #(8 * 32)]
    stp     q18, q19, [x0, #(9 * 32)]
    stp     q20, q21, [x0, #(10 * 32)]
    stp     q22, q23, [x0, #(11 * 32)]
    stp     q24, q25, [x0, #(12 * 32)]
    stp     q26, q27, [x0, #(13 * 32)]
    stp     q28, q29, [x0, #(14 * 32)]
    stp     q30, q31, [x0, #(15 * 32)]
    mrs     x1, fpsr
    mrs     x2, fpcr
    add     x3, x0, #(16 * 32)
    stp     x1, x2, [x3]
.endm
.macro restore_all
    add     x0, sp, #(22 * 8)
    add     x3, x0, #(16 * 32)
    ldp     x1, x2, [x3]
    msr     fpsr, x1
    msr     fpcr, x2
    ldp     q0, q1, [x0, #(0 * 32)]
    ldp     q2, q3, [x0, #(1 * 32)]
    ldp     q4, q5, [x0, #(2 * 32)]
    ldp     q6, q7, [x0, #(3 * 32)]
    ldp     q8, q9, [x0, #(4 * 32)]
    ldp     q10, q11, [x0, #(5 * 32)]
    ldp     q12, q13, [x0, #(6 * 32)]
    ldp     q14, q15, [x0, #(7 * 32)]
    ldp     q16, q17, [x0, #(8 * 32)]
    ldp     q18, q19, [x0, #(9 * 32)]
    ldp     q20, q21, [x0, #(10 * 32)]
    ldp     q22, q23, [x0, #(11 * 32)]
    ldp     q24, q25, [x0, #(12 * 32)]
    ldp     q26, q27, [x0, #(13 * 32)]
    ldp     q28, q29, [x0, #(14 * 32)]
    ldp     q30, q31, [x0, #(15 * 32)]
    ldp     x0, x1, [sp, #(0 * 8)]
    ldp     x2, x3, [sp, #(2 * 8)]
    ldp     x4, x5, [sp, #(4 * 8)]
    ldp     x6, x7, [sp, #(6 * 8)]
    ldp     x8, x9, [sp, #(8 * 8)]
    ldp     x10, x11, [sp, #(10 * 8)]
    ldp     x12, x13, [sp, #(12 * 8)]
    ldp     x14, x15, [sp, #(14 * 8)]
    ldp     x16, x17, [sp, #(16 * 8)]
    ldp     x18, x29, [sp, #(18 * 8)]
    ldr     x30, [sp, #(20 * 8)]
    add     sp, sp, #(22 * 8 + 32 * 16 + 16)
.endm

.macro fault index
    mov     x0, #\index
    mrs     x1, elr_el1
    mrs     x2, esr_el1
    mrs     x3, far_el1
    bl      cpu_fault
.endm

    .balign 2048
vectors:
    .balign 128
    fault 0                             // Current EL, SP0
    .balign 128
    fault 1
    .balign 128
    fault 2
    .balign 128
    fault 3
    .balign 128
    fault 4                             // Current EL, SPx: sync
    .balign 128
    b       irq                         //                  IRQ
    .balign 128
    fault 6                             //                  FIQ
    .balign 128
    fault 7                             //                  SError
    .balign 128
    fault 8                             // Lower EL: none runs
    .balign 128
    fault 9
    .balign 128
    fault 10
    .balign 128
    fault 11
    .balign 128
    fault 12
    .balign 128
    fault 13
    .balign 128
    fault 14
    .balign 128
    fault 15

irq:
    save_all
    bl      irq_entry
    restore_all
    eret
