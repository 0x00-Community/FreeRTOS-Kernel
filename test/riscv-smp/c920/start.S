/*
 * FreeRTOS Kernel <DEVELOPMENT BRANCH>
 * Copyright (C) 2021 Amazon.com, Inc. or its affiliates. All Rights Reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * https://www.FreeRTOS.org
 * https://github.com/FreeRTOS
 *
 */
/* T-Head C920 on KS1: the host points both cores at _start through the C920
 * subsystem block and releases them from reset in M mode, caches off.
 * Progress is written to a CCU0 reserved register (MMIO, not cached) so the
 * host can see how far a core got if the run never reaches the log. */
    .equ STAGE, 0x0A231238          /* CCU0 reserved registers, one word per hart */
    .equ MSMPR, 0x7f3
    .equ MHCR, 0x7c1
    .equ MCOR, 0x7c2

    .section .text.start
    .global _start
_start:
    csrw    mie, zero
    li      t1, 0x2000
    csrs    mstatus, t1             /* FS = Initial: the build uses the FPU */
    csrr    t0, mhartid
    li      t2, STAGE
    slli    t1, t0, 2
    add     t2, t2, t1              /* t2 = this hart's stage register */
    li      t1, 0x10
    sw      t1, 0(t2)               /* stage 0x10: core is running */

    /* Cache coherency between the two cores must be on before the caches:
     * without msmpr.SMPEN a core's atomic stays in its own L1. */
    li      t1, 1
    csrs    MSMPR, t1
    /* The L1 caches are not invalidated by reset: invalidate the I and D
     * caches, BHT and BTB before turning the caches on. */
    li      t1, 0x70013
    csrw    MCOR, t1
    csrsi   MHCR, 0x7               /* IE | DE | WA (caches are off after reset) */
    li      t1, 0x11
    sw      t1, 0(t2)               /* stage 0x11: caches on */

    la      sp, __stack_top
    li      t1, 16384               /* 16 KiB boot stack per hart */
    mul     t1, t1, t0
    sub     sp, sp, t1
    la      t1, freertos_risc_v_trap_handler
    csrw    mtvec, t1
    bnez    t0, secondary

    la      t1, __bss_start
    la      t3, __bss_end
1:  bgeu    t1, t3, 2f
    sd      zero, 0(t1)
    addi    t1, t1, 8
    j       1b
2:  fence   rw, rw
    la      t1, xBootDone
    li      t3, 1
    sw      t3, 0(t1)
    li      t1, 0x20
    sw      t1, 0(t2)               /* stage 0x20: core 0 enters main */
    call    main
    j       .

secondary:
    li      t1, 2                   /* park harts beyond configNUMBER_OF_CORES */
    bgeu    t0, t1, 3f
    la      t1, xBootDone
4:  lw      t3, 0(t1)
    beqz    t3, 4b
    fence   rw, rw
    li      t1, 0x21
    sw      t1, 0(t2)               /* stage 0x21: core 1 saw core 0 boot */
    call    vPortStartSecondaryCore
3:  wfi
    j       3b

    .section .data
    .global xBootDone
xBootDone: .word 0
