#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#define configNUMBER_OF_CORES                 2
#define configCPU_CLOCK_HZ                    10000000   /* QEMU virt mtime rate */
#define configTICK_RATE_HZ                    1000
#define configMTIME_BASE_ADDRESS              ( 0x0200BFF8UL )
#define configMTIMECMP_BASE_ADDRESS           ( 0x02004000UL )
#define configMSIP_BASE_ADDRESS               ( 0x02000000UL )
#define configISR_STACK_SIZE_WORDS            1024
#define configUSE_PREEMPTION                  1
#define configUSE_TIME_SLICING                1
#define configMAX_PRIORITIES                  8
#define configMINIMAL_STACK_SIZE              512
#define configTOTAL_HEAP_SIZE                 ( 256 * 1024 )
#define configUSE_IDLE_HOOK                   0
#define configUSE_PASSIVE_IDLE_HOOK           0
#define configUSE_TICK_HOOK                   0
#define configUSE_16_BIT_TICKS                0
#define configUSE_MUTEXES                     1
#define configUSE_COUNTING_SEMAPHORES         1
#define configUSE_TIMERS                      0
#define configCHECK_FOR_STACK_OVERFLOW        2
#define configRUN_MULTIPLE_PRIORITIES         1
#define configUSE_CORE_AFFINITY               1
#define configTASK_RETURN_ADDRESS             vTaskReturned
#define INCLUDE_vTaskDelay                    1
#define INCLUDE_xTaskGetSchedulerState        1
#define INCLUDE_vTaskDelete                   1
#ifndef __ASSEMBLER__
void vTaskReturned( void );
void vAssertCalled( const char * f, int l );
#define configASSERT( x )    if( ( x ) == 0 ) vAssertCalled( __FILE__, __LINE__ )
#endif
#endif
