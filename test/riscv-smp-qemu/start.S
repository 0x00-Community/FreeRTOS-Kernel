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
