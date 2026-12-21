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

/* Two-core test of the RISC-V SMP port, shared by the QEMU virt and the
 * T-Head C920 builds (platform code in qemu/ and c920/).
 * Positive cases must all pass.  Each NEGATIVE_* build removes one thing the
 * port provides and must fail, which shows the tests can detect it:
 *   NEGATIVE          no critical section / mutex around the shared counters
 *   NEGATIVE_NO_IPI   no yield interrupt to the other core
 *   NEGATIVE_NO_TICK  the tick interrupt does not advance the tick count */
#include <stdint.h>
#include <stddef.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

/* Provided by the platform (qemu/platform.c, c920/platform.c). */
void vTestPutc( char c );
void vTestExit( int pass );

void * memset( void * d,
               int c,
               size_t n )
{
    uint8_t * p = d;

    while( n-- )
    {
        *p++ = ( uint8_t ) c;
    }

    return d;
}
void * memcpy( void * d,
               const void * s,
               size_t n )
{
    uint8_t * p = d;
    const uint8_t * q = s;

    while( n-- )
    {
        *p++ = *q++;
    }

    return d;
}
int memcmp( const void * a,
            const void * b,
            size_t n )
{
    const uint8_t * p = a, * q = b;

    for( ; n; n--, p++, q++ )
    {
        if( *p != *q )
        {
            return *p - *q;
        }
    }

    return 0;
}
size_t strlen( const char * s )
{
    size_t n = 0;

    while( s[ n ] )
    {
        n++;
    }

    return n;
}

static SemaphoreHandle_t xPrintMutex;

static void prvPutc( char c )
{
    vTestPutc( c );
}
static void prvPuts( const char * s )
{
    while( *s )
    {
        prvPutc( *s++ );
    }
}
static void prvPutUnsigned( unsigned long v )
{
    char b[ 24 ];
    int i = 0;

    do
    {
        b[ i++ ] = ( char ) ( '0' + v % 10 );
        v /= 10;
    } while( v );

    while( i )
    {
        prvPutc( b[ --i ] );
    }
}

static void prvExit( int pass )
{
    vTestExit( pass );

    for( ; ; )
    {
    }
}
static uint64_t prvTime( void )
{
    uint64_t t;

    __asm volatile ( "csrr %0, time" : "=r" ( t ) );
    return t;
}

void vAssertCalled( const char * f,
                    int l )
{
    taskDISABLE_INTERRUPTS();
    prvPuts( "ASSERT " );
    prvPuts( f );
    prvPutc( ':' );
    prvPutUnsigned( ( unsigned long ) l );
    prvPutc( '\n' );
    prvExit( 0 );
}
void vTaskReturned( void )
{
    configASSERT( 0 );
}
void vApplicationStackOverflowHook( TaskHandle_t t,
                                    char * n )
{
    ( void ) t;
    prvPuts( "STACK OVERFLOW " );
    prvPuts( n );
    prvExit( 0 );
}
void vApplicationMallocFailedHook( void )
{
    prvPuts( "MALLOC FAILED\n" );
    prvExit( 0 );
}

static int xFailures = 0;
static void prvReport( const char * name,
                       int ok,
                       unsigned long got,
                       unsigned long want )
{
    prvPuts( ok ? "PASS " : "FAIL " );
    prvPuts( name );
    prvPuts( " got=" );
    prvPutUnsigned( got );
    prvPuts( " want=" );
    prvPutUnsigned( want );
    prvPutc( '\n' );

    if( !ok )
    {
        xFailures++;
    }
}

static SemaphoreHandle_t xDone;
static void prvFinish( void )
{
    xSemaphoreGive( xDone );
    vTaskDelete( NULL );
}

static void prvSpin( volatile int n )
{
    while( n-- > 0 )
    {
    }
}

/* ---- T1: affinity ---- */
static volatile unsigned long ulRunOn[ 2 ], ulWrongCore;
static void prvPinned( void * pv )
{
    const BaseType_t xWant = ( BaseType_t ) ( uintptr_t ) pv;

    for( int i = 0; i < 20000; i++ )
    {
        if( portGET_CORE_ID() != xWant )
        {
            ulWrongCore++;
        }

        ulRunOn[ xWant ]++;

        if( ( i & 1023 ) == 0 )
        {
            taskYIELD();
        }
    }

    prvFinish();
}

/* ---- T2: critical section across cores ---- */
#define T2_TASKS    4
#define T2_ITERS    20000
static volatile unsigned long ulShared;
static void prvCritical( void * pv )
{
    ( void ) pv;

    for( int i = 0; i < T2_ITERS; i++ )
    {
        #ifndef NEGATIVE
            taskENTER_CRITICAL();
        #endif
        unsigned long v = ulShared;
        prvSpin( 20 );
        ulShared = v + 1;
        #ifndef NEGATIVE
            taskEXIT_CRITICAL();
        #endif
    }

    prvFinish();
}

/* ---- T3: wake a task on the other core (needs the yield interrupt) ---- */
#define T3_ROUNDS    2000
static SemaphoreHandle_t xWake;
static volatile unsigned long ulWoken;
static void prvWaiter( void * pv )
{
    ( void ) pv;

    for( ; ; )
    {
        xSemaphoreTake( xWake, portMAX_DELAY );
        ulWoken++;
    }
}
static void prvWaker( void * pv )
{
    ( void ) pv;

    for( unsigned long i = 0; i < T3_ROUNDS; i++ )
    {
        xSemaphoreGive( xWake );
        TickType_t t0 = xTaskGetTickCount();

        while( ulWoken <= i && ( xTaskGetTickCount() - t0 ) < 50 )
        {
        }

        if( ulWoken <= i )
        {
            break;                  /* the other core never ran the woken task */
        }
    }

    prvFinish();
}

/* ---- T4: mutex across cores ---- */
#define T4_ITERS    10000
static SemaphoreHandle_t xMutex;
static volatile unsigned long ulMutexShared;
static void prvMutexUser( void * pv )
{
    ( void ) pv;

    for( int i = 0; i < T4_ITERS; i++ )
    {
        #ifndef NEGATIVE
            xSemaphoreTake( xMutex, portMAX_DELAY );
        #endif
        unsigned long v = ulMutexShared;
        prvSpin( 20 );
        ulMutexShared = v + 1;
        #ifndef NEGATIVE
            xSemaphoreGive( xMutex );
        #endif
    }

    prvFinish();
}

/* Wait until n test tasks have finished; returns how many did. */
static int prvWaitDone( int n,
                        TickType_t xTimeout )
{
    int got = 0;

    while( got < n && xSemaphoreTake( xDone, xTimeout ) == pdTRUE )
    {
        got++;
    }

    return got;
}

static void prvController( void * pv )
{
    TaskHandle_t x[ 4 ];
    TickType_t t0;

    ( void ) pv;
    xDone = xSemaphoreCreateCounting( 8, 0 );

    /* T0: the tick interrupt advances the tick count.  Busy-wait on the time
    * CSR for 20 tick periods, so this does not depend on the tick itself. */
    {
        const uint64_t ullPeriod = ( uint64_t ) configCPU_CLOCK_HZ / configTICK_RATE_HZ;
        const uint64_t ullStart = prvTime();
        unsigned long d;
        t0 = xTaskGetTickCount();

        while( prvTime() - ullStart < 20 * ullPeriod )
        {
        }

        d = xTaskGetTickCount() - t0;
        prvReport( "tick_advances", d >= 18 && d <= 22, d, 20 );

        if( d < 18 )
        {
            prvPuts( "SOME FAILED\n" );
            prvExit( 0 );
        }                                                            /* vTaskDelay would never return */
    }

    /* T0b: vTaskDelay, and the tick period measured with the time CSR. */
    {
        const uint64_t ullWant = 100ULL * configCPU_CLOCK_HZ / configTICK_RATE_HZ;
        uint64_t ullStart, ullTook;
        unsigned long d;
        t0 = xTaskGetTickCount();
        ullStart = prvTime();
        vTaskDelay( 100 );
        ullTook = prvTime() - ullStart;
        d = xTaskGetTickCount() - t0;
        prvReport( "tick_delay_100", d >= 100 && d <= 102, d, 100 );
        prvReport( "tick_delay_100_time", ullTook >= ullWant * 99 / 100 && ullTook <= ullWant * 103 / 100, ( unsigned long ) ullTook, ( unsigned long ) ullWant );
    }

    /* T1 */
    xTaskCreateAffinitySet( prvPinned, "p0", configMINIMAL_STACK_SIZE, ( void * ) 0, 2, 1U << 0, &x[ 0 ] );
    xTaskCreateAffinitySet( prvPinned, "p1", configMINIMAL_STACK_SIZE, ( void * ) 1, 2, 1U << 1, &x[ 1 ] );
    prvReport( "finished", prvWaitDone( 2, 3000 ) == 2, 0, 0 );
    prvReport( "affinity_core0_ran", ulRunOn[ 0 ] == 20000, ulRunOn[ 0 ], 20000 );
    prvReport( "affinity_core1_ran", ulRunOn[ 1 ] == 20000, ulRunOn[ 1 ], 20000 );
    prvReport( "affinity_wrong_core", ulWrongCore == 0, ulWrongCore, 0 );

    /* T2 */
    for( int i = 0; i < T2_TASKS; i++ )
    {
        xTaskCreate( prvCritical, "crit", configMINIMAL_STACK_SIZE, NULL, 1, &x[ i ] );
    }

    prvReport( "finished", prvWaitDone( T2_TASKS, 10000 ) == T2_TASKS, 0, 0 );
    prvReport( "critical_shared_counter", ulShared == T2_TASKS * T2_ITERS, ulShared, T2_TASKS * T2_ITERS );

    /* T3 */
    xWake = xSemaphoreCreateBinary();
    xTaskCreateAffinitySet( prvWaiter, "wait", configMINIMAL_STACK_SIZE, NULL, 4, 1U << 1, NULL );
    xTaskCreateAffinitySet( prvWaker, "wake", configMINIMAL_STACK_SIZE, NULL, 2, 1U << 0, &x[ 0 ] );
    prvReport( "finished", prvWaitDone( 1, 10000 ) == 1, 0, 0 );
    prvReport( "cross_core_wake", ulWoken == T3_ROUNDS, ulWoken, T3_ROUNDS );

    /* T4 */
    xMutex = xSemaphoreCreateMutex();

    for( int i = 0; i < 2; i++ )
    {
        xTaskCreate( prvMutexUser, "mtx", configMINIMAL_STACK_SIZE, NULL, 1, &x[ i ] );
    }

    prvReport( "finished", prvWaitDone( 2, 10000 ) == 2, 0, 0 );
    prvReport( "mutex_shared_counter", ulMutexShared == 2 * T4_ITERS, ulMutexShared, 2 * T4_ITERS );

    prvPuts( xFailures == 0 ? "ALL PASS\n" : "SOME FAILED\n" );
    prvExit( xFailures == 0 );
}

int main( void )
{
    prvPuts( "riscv smp test: cores=" );
    prvPutUnsigned( configNUMBER_OF_CORES );
    prvPutc( '\n' );
    ( void ) xPrintMutex;
    xTaskCreateAffinitySet( prvController, "ctl", configMINIMAL_STACK_SIZE * 2, NULL, 3, 1U << 0, NULL );
    vTaskStartScheduler();
    prvPuts( "scheduler returned\n" );
    prvExit( 0 );
    return 0;
}

#ifdef NEGATIVE_NO_TICK

/* Linked with --wrap=xPortIncrementTick: the tick interrupt still fires but
 * the tick count never moves. */
    BaseType_t __wrap_xPortIncrementTick( void );
    BaseType_t __wrap_xPortIncrementTick( void )
    {
        return pdFALSE;
    }
#endif

#ifdef NEGATIVE_NO_IPI

/* Linked with --wrap=vPortYieldCore: drop every request to yield another
 * core, so a task woken for the other core is never switched in. */
    void __real_vPortYieldCore( BaseType_t xCoreID );
    void __wrap_vPortYieldCore( BaseType_t xCoreID )
    {
        if( xCoreID == portGET_CORE_ID() )
        {
            __real_vPortYieldCore( xCoreID );
        }
    }
#endif /* ifdef NEGATIVE_NO_IPI */
