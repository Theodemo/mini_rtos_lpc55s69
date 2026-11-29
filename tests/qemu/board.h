/* Test harness: replaces the LPC55S69 board.h when the kernel is built for
 * QEMU's mps2-an505 machine (Cortex-M33, secure state), the closest
 * emulated core to the LPC55S69. Only the CMSIS core is needed by the kernel.
 */
#ifndef _BOARD_H_
#define _BOARD_H_

#include <stdint.h>
#include <stddef.h>

typedef enum IRQn {
    NonMaskableInt_IRQn   = -14,
    HardFault_IRQn        = -13,
    MemoryManagement_IRQn = -12,
    BusFault_IRQn         = -11,
    UsageFault_IRQn       = -10,
    SecureFault_IRQn      = -9,
    SVCall_IRQn           = -5,
    DebugMonitor_IRQn     = -4,
    PendSV_IRQn           = -2,
    SysTick_IRQn          = -1,
    TEST_IRQn             = 0     /* used to emulate a button interrupt */
} IRQn_Type;

#define __CM33_REV              0x0000U
#define __SAUREGION_PRESENT     1U
#define __MPU_PRESENT           1U
#define __VTOR_PRESENT          1U
#define __NVIC_PRIO_BITS        3U     /* same as the LPC55S69 */
#define __Vendor_SysTickConfig  0U
#define __FPU_PRESENT           1U
#define __DSP_PRESENT           1U

#include "core_cm33.h"

extern uint32_t SystemCoreClock;

/* semihosting output and test result, see startup.c */
void sh_puts(const char *s);
void sh_putu(uint32_t v);
void test_exit(int ok);

#endif
