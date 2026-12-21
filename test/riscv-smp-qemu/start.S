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

/* QEMU virt: every hart starts here in M mode with a0 = mhartid. */
    .section .text.start
    .global _start
_start:
    csrr    t0, mhartid
    la      sp, __stack_top
    li      t1, 16384               /* 16 KiB boot stack per hart */
    mul     t1, t1, t0
    sub     sp, sp, t1
    la      t1, freertos_risc_v_trap_handler
    csrw    mtvec, t1
    bnez    t0, secondary
    la      t1, __bss_start
    la      t2, __bss_end
1:  bgeu    t1, t2, 2f
    sd      zero, 0(t1)
    addi    t1, t1, 8
    j       1b
2:  fence   rw, rw
    la      t1, xBootDone
    li      t2, 1
    sw      t2, 0(t1)
    call    main
    j       .
secondary:
    li      t1, 2                   /* park harts beyond configNUMBER_OF_CORES */
    bgeu    t0, t1, 3f
    la      t1, xBootDone
4:  lw      t2, 0(t1)
    beqz    t2, 4b
    fence   rw, rw
    call    vPortStartSecondaryCore
3:  wfi
    j       3b
    .section .data
    .global xBootDone
xBootDone: .word 0
