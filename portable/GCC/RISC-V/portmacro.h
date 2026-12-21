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


#ifndef PORTMACRO_H
#define PORTMACRO_H

/* *INDENT-OFF* */
#ifdef __cplusplus
    extern "C" {
#endif
/* *INDENT-ON* */

/*-----------------------------------------------------------
 * Port specific definitions.
 *
 * The settings in this file configure FreeRTOS correctly for the
 * given hardware and compiler.
 *
 * These settings should not be altered.
 *-----------------------------------------------------------
 */

/* Type definitions. */
#if __riscv_xlen == 64
    #define portSTACK_TYPE           uint64_t
    #define portBASE_TYPE            int64_t
    #define portUBASE_TYPE           uint64_t
    #define portMAX_DELAY            ( TickType_t ) 0xffffffffffffffffUL
    #define portPOINTER_SIZE_TYPE    uint64_t
#elif __riscv_xlen == 32
    #define portSTACK_TYPE           uint32_t
    #define portBASE_TYPE            int32_t
    #define portUBASE_TYPE           uint32_t
    #define portMAX_DELAY            ( TickType_t ) 0xffffffffUL
#else /* if __riscv_xlen == 64 */
    #error "Assembler did not define __riscv_xlen"
#endif /* if __riscv_xlen == 64 */

typedef portSTACK_TYPE   StackType_t;
typedef portBASE_TYPE    BaseType_t;
typedef portUBASE_TYPE   UBaseType_t;
typedef portUBASE_TYPE   TickType_t;

/* Legacy type definitions. */
#define portCHAR                   char
#define portFLOAT                  float
#define portDOUBLE                 double
#define portLONG                   long
#define portSHORT                  short

/* 32-bit tick type on a 32-bit architecture, so reads of the tick count do
 * not need to be guarded with a critical section. */
#define portTICK_TYPE_IS_ATOMIC    1
/*-----------------------------------------------------------*/

/* Architecture specifics. */
#define portSTACK_GROWTH          ( -1 )
#define portTICK_PERIOD_MS        ( ( TickType_t ) 1000 / configTICK_RATE_HZ )
#ifdef __riscv_32e
    #define portBYTE_ALIGNMENT    8     /* RV32E uses RISC-V EABI with reduced stack alignment requirements */
#else
    #define portBYTE_ALIGNMENT    16
#endif
/*-----------------------------------------------------------*/

/* Scheduler utilities. */
#define portYIELD()    __asm volatile ( "ecall" );

#if ( configNUMBER_OF_CORES == 1 )
    extern void vTaskSwitchContext( void );
    #define portEND_SWITCHING_ISR( xSwitchRequired ) \
    do                                               \
    {                                                \
        if( xSwitchRequired != pdFALSE )             \
        {                                            \
            traceISR_EXIT_TO_SCHEDULER();            \
            vTaskSwitchContext();                    \
        }                                            \
        else                                         \
        {                                            \
            traceISR_EXIT();                         \
        }                                            \
    } while( 0 )
#else /* if ( configNUMBER_OF_CORES == 1 ) */
    extern void vTaskSwitchContext( BaseType_t xCoreID );
    #define portEND_SWITCHING_ISR( xSwitchRequired )        \
    do                                                      \
    {                                                       \
        if( xSwitchRequired != pdFALSE )                    \
        {                                                   \
            traceISR_EXIT_TO_SCHEDULER();                   \
            vTaskSwitchContext( portGET_CORE_ID() );        \
        }                                                   \
        else                                                \
        {                                                   \
            traceISR_EXIT();                                \
        }                                                   \
    } while( 0 )
#endif /* if ( configNUMBER_OF_CORES == 1 ) */
#define portYIELD_FROM_ISR( x )    portEND_SWITCHING_ISR( x )
/*-----------------------------------------------------------*/

/* Critical section management. */
#define portDISABLE_INTERRUPTS()                                   __asm volatile ( "csrc mstatus, 8" )
#define portENABLE_INTERRUPTS()                                    __asm volatile ( "csrs mstatus, 8" )

#if ( configNUMBER_OF_CORES == 1 )
    #define portCRITICAL_NESTING_IN_TCB    0

    extern size_t xCriticalNesting;
    #define portENTER_CRITICAL()      \
    {                                 \
        portDISABLE_INTERRUPTS();     \
        xCriticalNesting++;           \
    }

    #define portEXIT_CRITICAL()          \
    {                                    \
        xCriticalNesting--;              \
        if( xCriticalNesting == 0 )      \
        {                                \
            portENABLE_INTERRUPTS();     \
        }                                \
    }
#endif /* if ( configNUMBER_OF_CORES == 1 ) */
/*-----------------------------------------------------------*/

/* Symmetric multiprocessing (SMP) support.
 *
 * Each hart is one FreeRTOS core and the core ID is the value of mhartid, so
 * the harts used by FreeRTOS must be numbered 0 to configNUMBER_OF_CORES - 1.
 * A core is asked to yield by setting its machine software interrupt pending
 * bit (the msip register in the CLINT), the tick interrupt is generated on
 * core 0 only, and the critical nesting count is held in the TCB of the task
 * running on each core.  See the "SMP" section of readme.txt for the start up
 * sequence the application must follow. */
#if ( configNUMBER_OF_CORES > 1 )

    #ifndef __riscv_atomic
        #error "configNUMBER_OF_CORES > 1 requires the RISC-V A (atomic) extension."
    #endif

    #define portCRITICAL_NESTING_IN_TCB    1

    static inline __attribute__( ( always_inline ) ) BaseType_t xPortGetCoreID( void )
    {
        UBaseType_t uxHartId;

        __asm volatile ( "csrr %0, mhartid" : "=r" ( uxHartId ) );

        return ( BaseType_t ) uxHartId;
    }

    static inline __attribute__( ( always_inline ) ) UBaseType_t uxPortSetInterruptMask( void )
    {
        UBaseType_t uxMstatus;

        /* Clear mstatus.MIE and return its previous value (0 or 8). */
        __asm volatile ( "csrrci %0, mstatus, 8" : "=r" ( uxMstatus )::"memory" );

        return uxMstatus & ( UBaseType_t ) 8U;
    }

    static inline __attribute__( ( always_inline ) ) void vPortClearInterruptMask( UBaseType_t uxMask )
    {
        /* uxMask is 8 if mstatus.MIE was set when the mask was taken. */
        __asm volatile ( "csrs mstatus, %0" ::"r" ( uxMask ) : "memory" );
    }

    extern void vPortYieldCore( BaseType_t xCoreID );
    extern void vPortRecursiveLock( BaseType_t xCoreID,
                                    UBaseType_t uxLock,
                                    BaseType_t xAcquire );
    extern void vTaskEnterCritical( void );
    extern void vTaskExitCritical( void );
    extern UBaseType_t vTaskEnterCriticalFromISR( void );
    extern void vTaskExitCriticalFromISR( UBaseType_t uxSavedInterruptStatus );

    #define portGET_CORE_ID()                         xPortGetCoreID()
    #define portYIELD_CORE( xCoreID )                 vPortYieldCore( xCoreID )

    #define portSET_INTERRUPT_MASK()                  uxPortSetInterruptMask()
    #define portCLEAR_INTERRUPT_MASK( x )             vPortClearInterruptMask( x )
    #define portSET_INTERRUPT_MASK_FROM_ISR()         uxPortSetInterruptMask()
    #define portCLEAR_INTERRUPT_MASK_FROM_ISR( x )    vPortClearInterruptMask( x )

    #define portENTER_CRITICAL()                      vTaskEnterCritical()
    #define portEXIT_CRITICAL()                       vTaskExitCritical()
    #define portENTER_CRITICAL_FROM_ISR()             vTaskEnterCriticalFromISR()
    #define portEXIT_CRITICAL_FROM_ISR( x )           vTaskExitCriticalFromISR( x )

    #define portTASK_LOCK                             ( ( UBaseType_t ) 0U )
    #define portISR_LOCK                              ( ( UBaseType_t ) 1U )
    #define portGET_TASK_LOCK( xCoreID )              vPortRecursiveLock( ( xCoreID ), portTASK_LOCK, pdTRUE )
    #define portRELEASE_TASK_LOCK( xCoreID )          vPortRecursiveLock( ( xCoreID ), portTASK_LOCK, pdFALSE )
    #define portGET_ISR_LOCK( xCoreID )               vPortRecursiveLock( ( xCoreID ), portISR_LOCK, pdTRUE )
    #define portRELEASE_ISR_LOCK( xCoreID )           vPortRecursiveLock( ( xCoreID ), portISR_LOCK, pdFALSE )

    /* Called by each secondary core, after its own initialisation, to enter
     * the scheduler.  Does not return. */
    extern void vPortStartSecondaryCore( void );

#endif /* if ( configNUMBER_OF_CORES > 1 ) */
/*-----------------------------------------------------------*/

/* Architecture specific optimisations. */
#ifndef configUSE_PORT_OPTIMISED_TASK_SELECTION
    #if ( configNUMBER_OF_CORES == 1 )
        #define configUSE_PORT_OPTIMISED_TASK_SELECTION    1
    #else
        #define configUSE_PORT_OPTIMISED_TASK_SELECTION    0 /* Not supported by the SMP kernel. */
    #endif
#endif

#if ( configUSE_PORT_OPTIMISED_TASK_SELECTION == 1 )

/* Check the configuration. */
    #if ( configMAX_PRIORITIES > 32 )
        #error "configUSE_PORT_OPTIMISED_TASK_SELECTION can only be set to 1 when configMAX_PRIORITIES is less than or equal to 32.  It is very rare that a system requires more than 10 to 15 difference priorities as tasks that share a priority will time slice."
    #endif

/* Store/clear the ready priorities in a bit map. */
    #define portRECORD_READY_PRIORITY( uxPriority, uxReadyPriorities )    ( uxReadyPriorities ) |= ( 1UL << ( uxPriority ) )
    #define portRESET_READY_PRIORITY( uxPriority, uxReadyPriorities )     ( uxReadyPriorities ) &= ~( 1UL << ( uxPriority ) )

/*-----------------------------------------------------------*/

    #define portGET_HIGHEST_PRIORITY( uxTopPriority, uxReadyPriorities )    uxTopPriority = ( 31UL - __builtin_clz( uxReadyPriorities ) )

#endif /* configUSE_PORT_OPTIMISED_TASK_SELECTION */


/*-----------------------------------------------------------*/

/* Task function macros as described on the FreeRTOS.org WEB site. These are
 * not necessary for to use this port.  They are defined so the common demo
 * files (which build with all the ports) will build. */
#define portTASK_FUNCTION_PROTO( vFunction, pvParameters )    void vFunction( void * pvParameters )
#define portTASK_FUNCTION( vFunction, pvParameters )          void vFunction( void * pvParameters )

/*-----------------------------------------------------------*/

#define portNOP()    __asm volatile ( " nop " )
#define portINLINE              __inline

#ifndef portFORCE_INLINE
    #define portFORCE_INLINE    inline __attribute__( ( always_inline ) )
#endif

#define portMEMORY_BARRIER()    __asm volatile ( "" ::: "memory" )
/*-----------------------------------------------------------*/

/* configCLINT_BASE_ADDRESS is a legacy definition that was replaced by the
 * configMTIME_BASE_ADDRESS and configMTIMECMP_BASE_ADDRESS definitions.  For
 * backward compatibility derive the newer definitions from the old if the old
 * definition is found. */
#if defined( configCLINT_BASE_ADDRESS ) && !defined( configMTIME_BASE_ADDRESS ) && ( configCLINT_BASE_ADDRESS == 0 )

/* Legacy case where configCLINT_BASE_ADDRESS was defined as 0 to indicate
 * there was no CLINT.  Equivalent now is to set the MTIME and MTIMECMP
 * addresses to 0. */
    #define configMTIME_BASE_ADDRESS       ( 0 )
    #define configMTIMECMP_BASE_ADDRESS    ( 0 )
#elif defined( configCLINT_BASE_ADDRESS ) && !defined( configMTIME_BASE_ADDRESS )

/* Legacy case where configCLINT_BASE_ADDRESS was set to the base address of
 * the CLINT.  Equivalent now is to derive the MTIME and MTIMECMP addresses
 * from the CLINT address. */
    #define configMTIME_BASE_ADDRESS       ( ( configCLINT_BASE_ADDRESS ) + 0xBFF8UL )
    #define configMTIMECMP_BASE_ADDRESS    ( ( configCLINT_BASE_ADDRESS ) + 0x4000UL )
#elif !defined( configMTIME_BASE_ADDRESS ) || !defined( configMTIMECMP_BASE_ADDRESS )
    #error "configMTIME_BASE_ADDRESS and configMTIMECMP_BASE_ADDRESS must be defined in FreeRTOSConfig.h.  Set them to zero if there is no MTIME (machine time) clock.  See www.FreeRTOS.org/Using-FreeRTOS-on-RISC-V.html"
#endif /* if defined( configCLINT_BASE_ADDRESS ) && !defined( configMTIME_BASE_ADDRESS ) && ( configCLINT_BASE_ADDRESS == 0 ) */

/* *INDENT-OFF* */
#ifdef __cplusplus
    }
#endif
/* *INDENT-ON* */

#endif /* PORTMACRO_H */
