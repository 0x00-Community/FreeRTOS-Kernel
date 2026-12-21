/*
 * The FreeRTOS kernel's RISC-V port is split between the the code that is
 * common across all currently supported RISC-V chips (implementations of the
 * RISC-V ISA), and code that tailors the port to a specific RISC-V chip:
 *
 * + FreeRTOS\Source\portable\GCC\RISC-V\portASM.S contains the code that
 *   is common to all currently supported RISC-V chips.  There is only one
 *   portASM.S file because the same file is built for all RISC-V target chips.
 *
 * + Header files called freertos_risc_v_chip_specific_extensions.h contain the
 *   code that tailors the FreeRTOS kernel's RISC-V port to a specific RISC-V
 *   chip.  There are multiple freertos_risc_v_chip_specific_extensions.h files
 *   as there are multiple RISC-V chip implementations.
 *
 * !!!NOTE!!!
 * TAKE CARE TO INCLUDE THE CORRECT freertos_risc_v_chip_specific_extensions.h
 * HEADER FILE FOR THE CHIP IN USE.  This is done using the assembler's (not the
 * compiler's!) include path.  For example, if the chip in use includes a core
 * local interrupter (CLINT) and does not include any chip specific register
 * extensions then add the path below to the assembler's include path:
 * FreeRTOS\Source\portable\GCC\RISC-V\chip_specific_extensions\RV32I_CLINT_no_extensions
 *
 */

/*
 * SMP
 * ===
 *
 * The port supports symmetric multiprocessing (configNUMBER_OF_CORES > 1) on
 * harts that run in machine mode and implement the A (atomic) extension.
 *
 * + Core IDs: each hart is one FreeRTOS core and its core ID is the value of
 *   mhartid, so the harts used by FreeRTOS must be numbered 0 to
 *   configNUMBER_OF_CORES - 1.  Harts with a higher mhartid must not enter
 *   FreeRTOS.
 *
 * + Configuration, in FreeRTOSConfig.h:
 *   - configNUMBER_OF_CORES: the number of harts that run FreeRTOS.
 *     portASM.S does not include FreeRTOSConfig.h, so the same value must
 *     also be given to the assembler (for example -DconfigNUMBER_OF_CORES=2).
 *     A mismatch fails to link (pxCurrentTCB or pxCurrentTCBs is undefined).
 *   - configISR_STACK_SIZE_WORDS: required.  The port allocates one interrupt
 *     stack of this size for each core.  The linker script stack top
 *     (__freertos_irq_stack_top) is not used.
 *   - configMSIP_BASE_ADDRESS: required.  The address of the msip register of
 *     hart 0; the register of hart N is at configMSIP_BASE_ADDRESS + 4 * N, as
 *     on a standard CLINT (where it is the CLINT base address).  A core asks
 *     another core to yield by writing 1 to that core's msip register; the
 *     machine software interrupt (mcause 3) is handled by the port.
 *   - configMTIME_BASE_ADDRESS and configMTIMECMP_BASE_ADDRESS: as for a
 *     single core.  The tick interrupt is generated on core 0 only, using the
 *     mtimecmp register of hart 0.  A chip that cannot use the default timer
 *     set up can provide its own vPortSetupTimerInterrupt(), which is a weak
 *     function.  On a 64-bit core whose CLINT only takes 32-bit accesses,
 *     define portasmMTIMECMP_32BIT_ACCESS to 1 in
 *     freertos_risc_v_chip_specific_extensions.h so that the tick handler
 *     writes mtimecmp as two 32-bit words.
 *   - configUSE_PORT_OPTIMISED_TASK_SELECTION must be 0 (the default for SMP).
 *
 * + Trap vector: every core must point mtvec at freertos_risc_v_trap_handler
 *   (or, in vectored mode, route the machine software interrupt to
 *   freertos_risc_v_msip_interrupt_handler and the machine timer interrupt to
 *   freertos_risc_v_mtimer_interrupt_handler) before it enables interrupts.
 *
 * + Start up sequence:
 *   1. All cores start with machine interrupts disabled (mstatus.MIE = 0) and
 *      set up their own stack pointer and mtvec.
 *   2. Core 0 initializes memory (.data, .bss), creates the application's
 *      tasks and other objects, then calls vTaskStartScheduler().  It must be
 *      core 0 that starts the scheduler, as core 0 generates the tick.
 *   3. Every other core waits until core 0 has initialized memory, then calls
 *      vPortStartSecondaryCore(), which does not return.  It waits until core
 *      0 has started the scheduler, enables its software and external
 *      interrupts, and starts running tasks.  xPortStartScheduler() on core 0
 *      waits until every other core has done so before core 0 starts its
 *      first task.
 *
 * + Critical sections and locks: the critical nesting count is held in the
 *   TCB (portCRITICAL_NESTING_IN_TCB is 1).  The task lock and the ISR lock
 *   are recursive spinlocks taken with compare-and-swap (lr/sc), so the lock
 *   variables must be in memory that supports LR/SC reservations on all
 *   cores.
 */
