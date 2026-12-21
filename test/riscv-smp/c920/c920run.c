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

/* Host side of the C920 board test (KS1, runs on the board host).
 *
 *   c920run run IMAGE.bin   DMA the image to 0x1_C000_0000, point both C920
 *                           cores at it through the C920 subsystem block,
 *                           release them from reset in M mode and print the
 *                           test log until the test reports done.
 *                           Exit 0 if every case passed.
 *   c920run reset           Soft reset the card, then wait until the firmware
 *                           in NOR is back (OS and DeviceRT ready).
 *
 * Nothing is written to NOR.  The L2 is never flushed from here: a flush
 * while a core is held in reset hangs the L2. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define DEV          "/dev/calculet0"
#define IOC_REG      0xC0146702UL         /* BAR register read / write */
#define IOC_DMA      0xC0206400UL         /* DMA to / from device memory */
#define IOC_RESET    ( ( 'p' << 8 ) | 3 ) /* card soft reset */
#define BAR2_BASE    0x08000000UL

#define IMG          0x1C0000000ULL       /* must match c920/link.ld */
#define LOG          0x1C0100000ULL
#define LOG_BYTES    ( 64U * 1024U )
#define LOG_MAGIC    0x474F4C54U

#define C9           0x0A239000UL         /* C920 subsystem block */
#define C9_RST0      ( C9 + 0x00 )        /* core 0: reset (0 = held), start address lo / hi */
#define C9_PC0       ( C9 + 0x04 )
#define C9_RST1      ( C9 + 0x0C )        /* core 1 */
#define C9_PC1       ( C9 + 0x10 )
#define STAGE        0x0A231238UL         /* CCU0 reserved registers, one per hart, written by start.S */
#define PMU_OS       0x0A23810CUL
#define PMU_DEVRT    0x0A238250UL

struct __attribute__( ( packed ) ) RegIo
{
    int32_t write;
    int32_t bar;
    uint64_t off;
    uint32_t val;
};
struct __attribute__( ( packed ) ) DmaIo
{
    int32_t to_dev;
    int32_t chan;
    uint64_t len;
    uint64_t buf;
    uint64_t addr;
};

static void die( const char * what )
{
    fprintf( stderr, "c920run: %s: %s\n", what, strerror( errno ) );
    exit( 2 );
}

static uint32_t rd( int fd,
                    unsigned long a )
{
    struct RegIo r = { 0, 2, a - BAR2_BASE, 0 };

    if( ioctl( fd, IOC_REG, &r ) != 0 )
    {
        die( "register read" );
    }

    return r.val;
}

static void wr( int fd,
                unsigned long a,
                uint32_t v )
{
    struct RegIo r = { 1, 2, a - BAR2_BASE, v };

    if( ioctl( fd, IOC_REG, &r ) != 0 )
    {
        die( "register write" );
    }
}

static void dma( int fd,
                 int to_dev,
                 uint64_t addr,
                 void * buf,
                 size_t len )
{
    struct DmaIo d = { to_dev, 0, len, ( uint64_t ) ( uintptr_t ) buf, addr };

    if( ioctl( fd, IOC_DMA, &d ) != 0 )
    {
        die( to_dev ? "DMA write" : "DMA read" );
    }
}

/* Program counter of a core through the debug read port of the C920 block
 * (sel 0 = core 0, 3 = core 1). */
static uint64_t pc( int fd,
                    uint32_t sel )
{
    uint32_t lo, hi;

    wr( fd, C9 + 0x60, sel );
    wr( fd, C9 + 0x64, 1 );
    lo = rd( fd, C9 + 0x68 );
    wr( fd, C9 + 0x60, sel | 8U );
    wr( fd, C9 + 0x64, 1 );
    hi = rd( fd, C9 + 0x68 ) & 0xffU;
    return ( ( uint64_t ) hi << 32 ) | lo;
}

static double now( void )
{
    struct timespec t;

    clock_gettime( CLOCK_MONOTONIC, &t );
    return ( double ) t.tv_sec + ( double ) t.tv_nsec / 1e9;
}

static void sleep_ms( unsigned ms )
{
    struct timespec t = { ms / 1000U, ( long ) ( ms % 1000U ) * 1000000L };

    nanosleep( &t, NULL );
}

static int run( int fd,
                const char * path )
{
    FILE * f = fopen( path, "rb" );
    uint8_t * img, * back, * log;
    long n;
    size_t len;
    uint32_t shown = 0;
    double t0;

    if( f == NULL )
    {
        die( path );
    }

    fseek( f, 0, SEEK_END );
    n = ftell( f );
    fseek( f, 0, SEEK_SET );
    len = ( ( size_t ) n + 63U ) & ~( size_t ) 63U;

    if( ( n <= 0 ) || ( len > 0x100000U ) )
    {
        fprintf( stderr, "c920run: bad image size %ld\n", n );
        return 2;
    }

    img = calloc( 1, len );
    back = calloc( 1, len );
    log = calloc( 1, LOG_BYTES );

    if( ( img == NULL ) || ( back == NULL ) || ( log == NULL ) )
    {
        die( "calloc" );
    }

    if( fread( img, 1, ( size_t ) n, f ) != ( size_t ) n )
    {
        die( "read image" );
    }

    fclose( f );

    printf( "c920run: image %ld B; C920 block before:", n );

    for( unsigned o = 0; o < 0x18; o += 4 )
    {
        printf( " %#x", rd( fd, C9 + o ) );
    }

    printf( "\n" );

    /* Hold both cores before touching their memory. */
    wr( fd, C9_RST0, 0 );
    wr( fd, C9_RST1, 0 );
    dma( fd, 1, IMG, img, len );
    dma( fd, 0, IMG, back, len );

    if( memcmp( img, back, len ) != 0 )
    {
        fprintf( stderr, "c920run: image read back differs\n" );
        return 2;
    }

    dma( fd, 1, LOG, log, LOG_BYTES ); /* zeroed log */
    wr( fd, STAGE, 0 );
    wr( fd, STAGE + 4, 0 );
    wr( fd, STAGE + 8, 0 );  /* log length, written by platform.c */
    wr( fd, STAGE + 12, 0 ); /* result */
    wr( fd, STAGE + 16, 0 ); /* tick count, from the tick hook */

    wr( fd, C9_PC0, ( uint32_t ) IMG );
    wr( fd, C9_PC0 + 4, ( uint32_t ) ( IMG >> 32 ) );
    wr( fd, C9_PC1, ( uint32_t ) IMG );
    wr( fd, C9_PC1 + 4, ( uint32_t ) ( IMG >> 32 ) );
    sleep_ms( 1 );
    wr( fd, C9_RST0, 1 ); /* core 0 first */
    sleep_ms( 10 );
    wr( fd, C9_RST1, 1 );
    t0 = now();

    for( ; ; )
    {
        uint32_t magic, length, done, pass;

        dma( fd, 0, LOG, log, LOG_BYTES );
        memcpy( &magic, log, 4 );
        memcpy( &length, log + 4, 4 );
        memcpy( &done, log + 8, 4 );
        memcpy( &pass, log + 12, 4 );

        if( magic == LOG_MAGIC )
        {
            if( length > LOG_BYTES - 64U )
            {
                length = LOG_BYTES - 64U;
            }

            if( length > shown )
            {
                fwrite( log + 64 + shown, 1, length - shown, stdout );
                fflush( stdout );
                shown = length;
            }

            if( done == 1U )
            {
                printf( "c920run: done after %.2f s, %s\n", now() - t0, pass == 1U ? "PASS" : "FAIL" );
                return pass == 1U ? 0 : 1;
            }
        }

        if( now() - t0 > 25.0 )
        {
            printf( "c920run: no result after 25 s; stage core0 %#x core1 %#x; core log length %u result %#x; DDR log magic %#x length %u done %u\n",
                    rd( fd, STAGE ), rd( fd, STAGE + 4 ), rd( fd, STAGE + 8 ), rd( fd, STAGE + 12 ), magic, length, done );
            {
                uint32_t t1 = rd( fd, STAGE + 16 );
                sleep_ms( 1000 );
                printf( "c920run: tick count %u, 1 s later %u\n", t1, rd( fd, STAGE + 16 ) );
            }

            for( int i = 0; i < 4; i++ )
            {
                printf( "c920run: pc core0 %#llx core1 %#llx\n", ( unsigned long long ) pc( fd, 0 ), ( unsigned long long ) pc( fd, 3 ) );
            }

            return 1;
        }

        sleep_ms( 50 );
    }
}

static int reset( int fd )
{
    double t0 = now();

    if( ioctl( fd, IOC_RESET ) != 0 )
    {
        die( "soft reset" );
    }

    close( fd );
    fd = -1;
    printf( "c920run: soft reset issued\n" );

    while( now() - t0 < 60.0 )
    {
        sleep_ms( 2000 );
        fd = open( DEV, O_RDWR );

        if( fd < 0 )
        {
            continue;
        }

        uint32_t os = rd( fd, PMU_OS ), dr = rd( fd, PMU_DEVRT );
        printf( "c920run: %.0f s os %#x devrt %#x\n", now() - t0, os, dr );

        if( ( os == 1U ) && ( dr == 1U ) )
        {
            return 0;
        }

        close( fd );
        fd = -1;
    }

    printf( "c920run: card not back after 60 s\n" );
    return 1;
}

int main( int argc,
          char ** argv )
{
    int fd = open( DEV, O_RDWR );

    if( fd < 0 )
    {
        die( DEV );
    }

    if( ( argc == 3 ) && ( strcmp( argv[ 1 ], "run" ) == 0 ) )
    {
        return run( fd, argv[ 2 ] );
    }

    if( ( argc == 2 ) && ( strcmp( argv[ 1 ], "reset" ) == 0 ) )
    {
        return reset( fd );
    }

    fprintf( stderr, "usage: c920run run IMAGE.bin | c920run reset\n" );
    return 2;
}
