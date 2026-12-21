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

/*-----------------------------------------------------------
 * Implementation of functions defined in portable.h for the RISC-V port.
 *----------------------------------------------------------*/

/* Scheduler includes. */
#include "FreeRTOS.h"
#include "task.h"
#include "portmacro.h"

/* Standard includes. */
#include "string.h"

#ifdef configCLINT_BASE_ADDRESS
    #warning "The configCLINT_BASE_ADDRESS constant has been deprecated. configMTIME_BASE_ADDRESS and configMTIMECMP_BASE_ADDRESS are currently being derived from the (possibly 0) configCLINT_BASE_ADDRESS setting.  Please update to define configMTIME_BASE_ADDRESS and configMTIMECMP_BASE_ADDRESS directly in place of configCLINT_BASE_ADDRESS. See www.FreeRTOS.org/Using-FreeRTOS-on-RISC-V.html"
#endif

#ifndef configMTIME_BASE_ADDRESS
    #warning "configMTIME_BASE_ADDRESS must be defined in FreeRTOSConfig.h. If the target chip includes a memory-mapped mtime register then set configMTIME_BASE_ADDRESS to the mapped address.  Otherwise set configMTIME_BASE_ADDRESS to 0.  See www.FreeRTOS.org/Using-FreeRTOS-on-RISC-V.html"
#endif

#ifndef configMTIMECMP_BASE_ADDRESS
    #warning "configMTIMECMP_BASE_ADDRESS must be defined in FreeRTOSConfig.h. If the target chip includes a memory-mapped mtimecmp register then set configMTIMECMP_BASE_ADDRESS to the mapped address.  Otherwise set configMTIMECMP_BASE_ADDRESS to 0.  See www.FreeRTOS.org/Using-FreeRTOS-on-RISC-V.html"
#endif

/* Let the user override the pre-loading of the initial RA. */
#ifdef configTASK_RETURN_ADDRESS
    #define portTASK_RETURN_ADDRESS    configTASK_RETURN_ADDRESS
#else
    #define portTASK_RETURN_ADDRESS    0
#endif

/* The stack used by interrupt service routines.  Set configISR_STACK_SIZE_WORDS
 * to use a statically allocated array as the interrupt stack.  Alternative leave
 * configISR_STACK_SIZE_WORDS undefined and update the linker script so that a
 * linker variable names __freertos_irq_stack_top has the same value as the top
 * of the stack used by main.  Using the linker script method will repurpose the
 * stack that was used by main before the scheduler was started for use as the
 * interrupt stack after the scheduler has started. */
#if ( configNUMBER_OF_CORES > 1 )
    #ifndef configISR_STACK_SIZE_WORDS
        #error "configISR_STACK_SIZE_WORDS must be defined when configNUMBER_OF_CORES > 1 so that each core has its own interrupt stack."
    #endif

    #ifndef configMSIP_BASE_ADDRESS
        #error "configMSIP_BASE_ADDRESS must be defined when configNUMBER_OF_CORES > 1.  Set it to the address of the msip register of hart 0 (the CLINT base address on a standard CLINT)."
    #endif

static __attribute__( ( aligned( 16 ) ) ) StackType_t xISRStack[ configNUMBER_OF_CORES ][ configISR_STACK_SIZE_WORDS ] = { 0 };

/* Top of the interrupt stack of each core, indexed by core ID. Filled in by
 * xPortStartScheduler() before any core uses it. */
/* MISRA Ref 8.4.1 [Declaration shall be visible] */
/* More details at: https://github.com/FreeRTOS/FreeRTOS-Kernel/blob/main/MISRA.md#rule-84 */
/* coverity[misra_c_2012_rule_8_4_violation] */
StackType_t xISRStackTops[ configNUMBER_OF_CORES ] = { 0 };

    #define portISR_STACK_FILL_BYTE    0xee
#elif defined( configISR_STACK_SIZE_WORDS )
static __attribute__( ( aligned( 16 ) ) ) StackType_t xISRStack[ configISR_STACK_SIZE_WORDS ] = { 0 };
const StackType_t xISRStackTop = ( StackType_t ) &( xISRStack[ configISR_STACK_SIZE_WORDS & ~portBYTE_ALIGNMENT_MASK ] );

/* Don't use 0xa5 as the stack fill bytes as that is used by the kernel for
 * the task stacks, and so will legitimately appear in many positions within
 * the ISR stack. */
    #define portISR_STACK_FILL_BYTE    0xee
#else  /* if ( configNUMBER_OF_CORES > 1 ) */
    extern const uint32_t __freertos_irq_stack_top[];
    const StackType_t xISRStackTop = ( StackType_t ) __freertos_irq_stack_top;
#endif /* if ( configNUMBER_OF_CORES > 1 ) */

/*
 * Setup the timer to generate the tick interrupts.  The implementation in this
 * file is weak to allow application writers to change the timer used to
 * generate the tick interrupt.
 */
void vPortSetupTimerInterrupt( void ) __attribute__( ( weak ) );

/*-----------------------------------------------------------*/

/* Used to program the machine timer compare register. */
uint64_t ullNextTime = 0ULL;
const uint64_t * pullNextTime = &ullNextTime;
const size_t uxTimerIncrementsForOneTick = ( size_t ) ( ( configCPU_CLOCK_HZ ) / ( configTICK_RATE_HZ ) ); /* Assumes increment won't go over 32-bits. */
volatile uint64_t * pullMachineTimerCompareRegister = NULL;

#if ( configNUMBER_OF_CORES == 1 )

/* Holds the critical nesting value - deliberately non-zero at start up to
 * ensure interrupts are not accidentally enabled before the scheduler starts. */
    size_t xCriticalNesting = ( size_t ) 0xaaaaaaaa;
    size_t * pxCriticalNesting = &xCriticalNesting;
#endif /* if ( configNUMBER_OF_CORES == 1 ) */

/* Used to catch tasks that attempt to return from their implementing function. */
size_t xTaskReturnAddress = ( size_t ) portTASK_RETURN_ADDRESS;

/* Set configCHECK_FOR_STACK_OVERFLOW to 3 to add ISR stack checking to task
 * stack checking.  A problem in the ISR stack will trigger an assert, not call
 * the stack overflow hook function (because the stack overflow hook is specific
 * to a task stack, not the ISR stack). */
#if defined( configISR_STACK_SIZE_WORDS ) && ( configCHECK_FOR_STACK_OVERFLOW > 2 ) && ( configNUMBER_OF_CORES == 1 )
    #warning "This path not tested, or even compiled yet."

    static const uint8_t ucExpectedStackBytes[] =
    {
        portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, \
        portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, \
        portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, \
        portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, \
        portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE, portISR_STACK_FILL_BYTE
    }; \

    #define portCHECK_ISR_STACK()    configASSERT( ( memcmp( ( void * ) xISRStack, ( void * ) ucExpectedStackBytes, sizeof( ucExpectedStackBytes ) ) == 0 ) )
#else /* if defined( configISR_STACK_SIZE_WORDS ) && ( configCHECK_FOR_STACK_OVERFLOW > 2 ) */
    /* Define the function away. */
    #define portCHECK_ISR_STACK()
#endif /* configCHECK_FOR_STACK_OVERFLOW > 2 */

/*-----------------------------------------------------------*/

#if ( configMTIME_BASE_ADDRESS != 0 ) && ( configMTIMECMP_BASE_ADDRESS != 0 )

    void vPortSetupTimerInterrupt( void )
    {
        uint32_t ulCurrentTimeHigh, ulCurrentTimeLow;
        volatile uint32_t * const pulTimeHigh = ( volatile uint32_t * const ) ( ( configMTIME_BASE_ADDRESS ) + 4UL ); /* 8-byte type so high 32-bit word is 4 bytes up. */
        volatile uint32_t * const pulTimeLow = ( volatile uint32_t * const ) ( configMTIME_BASE_ADDRESS );
        volatile uint32_t ulHartId;

        __asm volatile ( "csrr %0, mhartid" : "=r" ( ulHartId ) );

        pullMachineTimerCompareRegister = ( volatile uint64_t * ) ( configMTIMECMP_BASE_ADDRESS + ( ulHartId * sizeof( uint64_t ) ) );

        do
        {
            ulCurrentTimeHigh = *pulTimeHigh;
            ulCurrentTimeLow = *pulTimeLow;
        } while( ulCurrentTimeHigh != *pulTimeHigh );

        ullNextTime = ( uint64_t ) ulCurrentTimeHigh;
        ullNextTime <<= 32ULL; /* High 4-byte word is 32-bits up. */
        ullNextTime |= ( uint64_t ) ulCurrentTimeLow;
        ullNextTime += ( uint64_t ) uxTimerIncrementsForOneTick;
        *pullMachineTimerCompareRegister = ullNextTime;

        /* Prepare the time to use after the next tick interrupt. */
        ullNextTime += ( uint64_t ) uxTimerIncrementsForOneTick;
    }

#endif /* ( configMTIME_BASE_ADDRESS != 0 ) && ( configMTIMECMP_BASE_ADDRESS != 0 ) */
/*-----------------------------------------------------------*/

#if ( configNUMBER_OF_CORES > 1 )

/* A recursive spinlock.  The kernel only takes these locks with interrupts
 * disabled on the calling core, so a core never needs to wait for itself. */
    typedef struct xPORT_RECURSIVE_LOCK
    {
        uint32_t ulGate;          /* 0 when free, 1 when owned.  Only changed with atomic operations. */
        BaseType_t xOwnerCore;    /* Core that owns the lock, or portNO_OWNER_CORE. */
        UBaseType_t uxRecursion;  /* Number of times the owner has taken the lock. */
    } PortRecursiveLock_t;

    #define portNO_OWNER_CORE    ( ( BaseType_t ) -1 )
    #define portLOCK_COUNT       2U

    static PortRecursiveLock_t xPortLocks[ portLOCK_COUNT ] =
    {
        { 0U, portNO_OWNER_CORE, 0U },
        { 0U, portNO_OWNER_CORE, 0U }
    };

/* Set by core 0 once the scheduler data and the interrupt stacks are ready,
 * then by each secondary core once it can take a yield request. */
    static volatile BaseType_t xPrimaryCoreReady = pdFALSE;
    static volatile BaseType_t xSecondaryCoreReady[ configNUMBER_OF_CORES ] = { pdFALSE };

/* Called from portASM.S. */
    BaseType_t xPortIncrementTick( void );
    void vPortClearSoftwareInterrupt( void );

    static void prvWriteSoftwareInterrupt( BaseType_t xCoreID,
                                           uint32_t ulValue )
    {
        volatile uint32_t * const pulMsip = ( volatile uint32_t * ) ( ( configMSIP_BASE_ADDRESS ) + ( ( size_t ) xCoreID * sizeof( uint32_t ) ) );

        *pulMsip = ulValue;
    }
/*-----------------------------------------------------------*/

    void vPortYieldCore( BaseType_t xCoreID )
    {
        configASSERT( ( xCoreID >= 0 ) && ( xCoreID < ( BaseType_t ) configNUMBER_OF_CORES ) );

        /* Make the scheduler state written by this core visible before the
         * other core takes the interrupt.  The interrupt stays pending while
         * the target core has interrupts disabled, so this is also safe when
         * xCoreID is the calling core. */
        __asm volatile ( "fence iorw, iorw" ::: "memory" );
        prvWriteSoftwareInterrupt( xCoreID, 1U );
    }
/*-----------------------------------------------------------*/

    void vPortClearSoftwareInterrupt( void )
    {
        prvWriteSoftwareInterrupt( portGET_CORE_ID(), 0U );
        __asm volatile ( "fence iorw, iorw" ::: "memory" );
    }
/*-----------------------------------------------------------*/

    void vPortRecursiveLock( BaseType_t xCoreID,
                             UBaseType_t uxLock,
                             BaseType_t xAcquire )
    {
        PortRecursiveLock_t * const pxLock = &( xPortLocks[ uxLock ] );
        uint32_t ulExpected;

        configASSERT( ( xCoreID >= 0 ) && ( xCoreID < ( BaseType_t ) configNUMBER_OF_CORES ) );
        configASSERT( uxLock < portLOCK_COUNT );

        if( xAcquire != pdFALSE )
        {
            /* Only this core can set xOwnerCore to its own ID. */
            if( __atomic_load_n( &( pxLock->xOwnerCore ), __ATOMIC_RELAXED ) == xCoreID )
            {
                pxLock->uxRecursion++;
            }
            else
            {
                /* Take the gate with compare-and-swap (lr/sc), which never
                 * writes the gate unless it was free.  An unconditional swap
                 * (amoswap) could overwrite the release store of the owner. */
                for( ; ; )
                {
                    ulExpected = 0U;

                    if( __atomic_compare_exchange_n( &( pxLock->ulGate ), &ulExpected, 1U, pdFALSE, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED ) != pdFALSE )
                    {
                        break;
                    }

                    while( __atomic_load_n( &( pxLock->ulGate ), __ATOMIC_RELAXED ) != 0U )
                    {
                        /* Wait without writing until the gate looks free. */
                    }
                }

                configASSERT( pxLock->uxRecursion == 0U );
                pxLock->uxRecursion = 1U;
                __atomic_store_n( &( pxLock->xOwnerCore ), xCoreID, __ATOMIC_RELAXED );
            }
        }
        else
        {
            configASSERT( __atomic_load_n( &( pxLock->xOwnerCore ), __ATOMIC_RELAXED ) == xCoreID );
            configASSERT( pxLock->uxRecursion > 0U );

            pxLock->uxRecursion--;

            if( pxLock->uxRecursion == 0U )
            {
                __atomic_store_n( &( pxLock->xOwnerCore ), portNO_OWNER_CORE, __ATOMIC_RELAXED );
                __atomic_store_n( &( pxLock->ulGate ), 0U, __ATOMIC_RELEASE );
            }
        }
    }
/*-----------------------------------------------------------*/

    BaseType_t xPortIncrementTick( void )
    {
        BaseType_t xSwitchRequired;
        UBaseType_t uxSavedInterruptStatus;

        /* The SMP kernel requires the tick to be incremented inside a
         * critical section. */
        uxSavedInterruptStatus = taskENTER_CRITICAL_FROM_ISR();
        xSwitchRequired = xTaskIncrementTick();
        taskEXIT_CRITICAL_FROM_ISR( uxSavedInterruptStatus );

        return xSwitchRequired;
    }
/*-----------------------------------------------------------*/

    void vPortStartSecondaryCore( void )
    {
        extern void xPortStartFirstTask( void );
        const BaseType_t xCoreID = portGET_CORE_ID();

        configASSERT( ( xCoreID > 0 ) && ( xCoreID < ( BaseType_t ) configNUMBER_OF_CORES ) );

        /* Wait until core 0 has started the scheduler. */
        while( __atomic_load_n( &xPrimaryCoreReady, __ATOMIC_ACQUIRE ) == pdFALSE )
        {
        }

        /* Discard any stale yield request, then enable software and external
         * interrupts.  1<<3 for software interrupt, 1<<11 for external
         * interrupt.  The tick interrupt is only enabled on core 0. */
        vPortClearSoftwareInterrupt();
        __asm volatile ( "csrs mie, %0" ::"r" ( 0x808 ) );

        __atomic_store_n( &( xSecondaryCoreReady[ xCoreID ] ), pdTRUE, __ATOMIC_RELEASE );

        xPortStartFirstTask();

        /* Should not get here. */
        for( ; ; )
        {
        }
    }
/*-----------------------------------------------------------*/

#endif /* if ( configNUMBER_OF_CORES > 1 ) */

BaseType_t xPortStartScheduler( void )
{
    extern void xPortStartFirstTask( void );

    #if ( configNUMBER_OF_CORES > 1 )
    {
        BaseType_t xCoreID;

        /* The tick interrupt is generated on the core that starts the
         * scheduler, which must be core 0. */
        configASSERT( portGET_CORE_ID() == 0 );

        for( xCoreID = 0; xCoreID < ( BaseType_t ) configNUMBER_OF_CORES; xCoreID++ )
        {
            xISRStackTops[ xCoreID ] = ( StackType_t ) &( xISRStack[ xCoreID ][ configISR_STACK_SIZE_WORDS & ~portBYTE_ALIGNMENT_MASK ] );
            configASSERT( ( xISRStackTops[ xCoreID ] & portBYTE_ALIGNMENT_MASK ) == 0 );
        }

        #if ( configASSERT_DEFINED == 1 )
        {
            memset( ( void * ) xISRStack, portISR_STACK_FILL_BYTE, sizeof( xISRStack ) );
        }
        #endif /* configASSERT_DEFINED */
    }
    #elif ( configASSERT_DEFINED == 1 )
    {
        /* Check alignment of the interrupt stack - which is the same as the
         * stack that was being used by main() prior to the scheduler being
         * started. */
        configASSERT( ( xISRStackTop & portBYTE_ALIGNMENT_MASK ) == 0 );

        #ifdef configISR_STACK_SIZE_WORDS
        {
            memset( ( void * ) xISRStack, portISR_STACK_FILL_BYTE, sizeof( xISRStack ) );
        }
        #endif /* configISR_STACK_SIZE_WORDS */
    }
    #endif /* configASSERT_DEFINED */

    /* If there is a CLINT then it is ok to use the default implementation
     * in this file, otherwise vPortSetupTimerInterrupt() must be implemented to
     * configure whichever clock is to be used to generate the tick interrupt. */
    vPortSetupTimerInterrupt();

    #if ( ( configMTIME_BASE_ADDRESS != 0 ) && ( configMTIMECMP_BASE_ADDRESS != 0 ) )
    {
        /* Enable mtime and external interrupts.  1<<7 for timer interrupt,
         * 1<<11 for external interrupt.  _RB_ What happens here when mtime is
         * not present as with pulpino? */
        __asm volatile ( "csrs mie, %0" ::"r" ( 0x880 ) );
    }
    #endif /* ( configMTIME_BASE_ADDRESS != 0 ) && ( configMTIMECMP_BASE_ADDRESS != 0 ) */

    #if ( configNUMBER_OF_CORES > 1 )
    {
        BaseType_t xCoreID;

        /* Discard any stale yield request, then enable the software
         * interrupt used to request a yield (1<<3). */
        vPortClearSoftwareInterrupt();
        __asm volatile ( "csrs mie, %0" ::"r" ( 0x8 ) );

        /* Release the secondary cores and wait until each of them can take
         * a yield request. */
        __atomic_store_n( &xPrimaryCoreReady, pdTRUE, __ATOMIC_RELEASE );

        for( xCoreID = 1; xCoreID < ( BaseType_t ) configNUMBER_OF_CORES; xCoreID++ )
        {
            while( __atomic_load_n( &( xSecondaryCoreReady[ xCoreID ] ), __ATOMIC_ACQUIRE ) == pdFALSE )
            {
            }
        }
    }
    #endif /* if ( configNUMBER_OF_CORES > 1 ) */

    xPortStartFirstTask();

    /* Should not get here as after calling xPortStartFirstTask() only tasks
     * should be executing. */
    return pdFAIL;
}
/*-----------------------------------------------------------*/

void vPortEndScheduler( void )
{
    /* Not implemented. */
    for( ; ; )
    {
    }
}
/*-----------------------------------------------------------*/
