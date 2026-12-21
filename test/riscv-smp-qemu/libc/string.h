/* 最小 libc 头（riscv64-elf-gcc 无 newlib 头）；C920 固件的实现在 c920/src/plat/libc.c */
#ifndef DRT_STRING_H
#define DRT_STRING_H
#include <stddef.h>
void * memset( void * s, int c, size_t n );
void * memcpy( void * d, const void * s, size_t n );
void * memmove( void * d, const void * s, size_t n );
int memcmp( const void * a, const void * b, size_t n );
size_t strlen( const char * s );
#endif
