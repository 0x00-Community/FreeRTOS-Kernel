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
/* cspell:ignore MMIO DEVRT devrt */

/* T-Head C920 on KS1: the tick timer and the test log.
 *
 * vPortSetupTimerInterrupt() replaces the weak one in port.c.  The C920 CLINT
 * has mtimecmp (0x0400_4000 + 8 * hart) but no memory mapped mtime, so the
 * current time is read from the time CSR, which counts at the core clock.  The
 * CLINT only takes 32-bit accesses: the chip header sets
 * portasmMTIMECMP_32BIT_ACCESS so that portASM.S writes mtimecmp in halves.
 *
 * The log is a buffer in DDR at a fixed address.  The caches are on, so each
 * changed line is written back to DDR with th.dcache.cva (which goes past the
 * L2) before the host reads it. */
#include <stdint.h>
#include <stddef.h>
#include "FreeRTOS.h"
#include "task.h"

#define c920MTIMECMP_BASE      ( ( uintptr_t ) configMTIMECMP_BASE_ADDRESS )
#define c920LINE               64U
#define c920LOG_TEXT           ( ( 64U * 1024U ) - c920LINE )
#define c920LOG_MAGIC          0x474F4C54U /* "TLOG" */

/* CCU0 reserved registers (MMIO, not cached); start.S uses the first two
 * for the boot stage of each hart.  The host reads these when the log in DDR
 * shows nothing, to tell a run that stopped from a log that is not visible. */
#define c920MMIO_LOG_LENGTH    ( *( volatile uint32_t * ) 0x0A231240UL )
#define c920MMIO_RESULT        ( *( volatile uint32_t * ) 0x0A231244UL )
#define c920MMIO_TICK          ( *( volatile uint32_t * ) 0x0A231248UL )

typedef struct TestLog
{
    volatile uint32_t ulMagic;
    volatile uint32_t ulLength; /* Bytes of text written. */
    volatile uint32_t ulDone;   /* 1 once vTestExit() has run. */
    volatile uint32_t ulPass;   /* 1 if every case passed. */
    uint32_t ulFlushed;         /* Text bytes already written back (not read by the host). */
    uint8_t ucPad[ c920LINE - 20U ];
    volatile char cText[ c920LOG_TEXT ];
} TestLog_t;

/* At a fixed address (c920/link.ld), zeroed by the host before the run. */
extern TestLog_t __testlog_start;
#define xLog    __testlog_start

void vTestPutc( char c );
void vApplicationTickHook( void );
void vTestExit( int pass );

/* Used by portASM.S to program mtimecmp, defined in port.c. */
extern uint64_t ullNextTime;
extern const size_t uxTimerIncrementsForOneTick;
extern volatile uint64_t * pullMachineTimerCompareRegister;

void vPortSetupTimerInterrupt( void )
{
    uint64_t ullNow;
    uintptr_t uxHartId;

    __asm volatile ( "csrr %0, mhartid" : "=r" ( uxHartId ) );
    __asm volatile ( "csrr %0, time" : "=r" ( ullNow ) );

    pullMachineTimerCompareRegister = ( volatile uint64_t * ) ( c920MTIMECMP_BASE + ( uxHartId * sizeof( uint64_t ) ) );
    ullNextTime = ullNow + ( uint64_t ) uxTimerIncrementsForOneTick;
    {
        /* The CLINT only takes 32-bit accesses (a 64-bit store writes the low
         * word only).  Same order as portASM.S. */
        volatile uint32_t * const pulCompare = ( volatile uint32_t * ) pullMachineTimerCompareRegister;
        pulCompare[ 0 ] = 0xFFFFFFFFU;
        pulCompare[ 1 ] = ( uint32_t ) ( ullNextTime >> 32 );
        pulCompare[ 0 ] = ( uint32_t ) ullNextTime;
    }
    ullNextTime += ( uint64_t ) uxTimerIncrementsForOneTick;

    /* port.c only enables the timer interrupt itself when
     * configMTIME_BASE_ADDRESS is set.  1<<7 for the machine timer. */
    __asm volatile ( "csrs mie, %0" ::"r" ( 0x80 ) );
}

void vApplicationTickHook( void )
{
    c920MMIO_TICK = ( uint32_t ) xTaskGetTickCountFromISR();
}

static void prvWriteBack( const volatile void * pvFrom,
                          const volatile void * pvTo )
{
    uintptr_t uxLine = ( uintptr_t ) pvFrom & ~( uintptr_t ) ( c920LINE - 1U );

    for( ; uxLine < ( uintptr_t ) pvTo; uxLine += c920LINE )
    {
        __asm volatile ( "th.dcache.cva %0" ::"r" ( uxLine ) : "memory" );
    }

    __asm volatile ( "th.sync.s" ::: "memory" );
}

static void prvPublish( void )
{
    uint32_t ulLength = xLog.ulLength;

    prvWriteBack( &xLog.cText[ xLog.ulFlushed ], &xLog.cText[ ulLength ] );
    xLog.ulFlushed = ulLength;
    xLog.ulMagic = c920LOG_MAGIC;
    prvWriteBack( &xLog, &xLog.cText[ 0 ] );
    c920MMIO_LOG_LENGTH = ulLength;
}

void vTestPutc( char c )
{
    uint32_t ulLength = xLog.ulLength;

    if( ulLength < c920LOG_TEXT )
    {
        xLog.cText[ ulLength ] = c;
        xLog.ulLength = ulLength + 1U;
    }

    if( ( c == '\n' ) || ( ( xLog.ulLength - xLog.ulFlushed ) >= c920LINE ) )
    {
        prvPublish();
    }
}

void vTestExit( int pass )
{
    xLog.ulPass = ( pass != 0 ) ? 1U : 0U;
    xLog.ulDone = 1U;
    prvPublish();
    c920MMIO_RESULT = ( pass != 0 ) ? 0x5555U : 0x3333U;
}
