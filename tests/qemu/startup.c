/* Minimal start-up code for QEMU mps2-an505 (Cortex-M33, secure state).
 * Output goes through semihosting (QEMU: -semihosting-config
 * enable=on,userspace=on so that unprivileged tasks can print).
 */
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include "board.h"

extern uint32_t __StackTop, __bss_start__, __bss_end__, __HeapLimit;
extern char end;
extern int main(void);

void SVC_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void Test_IRQHandler(void) __attribute__((weak, alias("Fault_Handler")));

uint32_t SystemCoreClock = 25000000;

/*************************** semihosting ***************************/
static uint32_t semihost(uint32_t op, const void *arg)
{
    register uint32_t r0 __asm__("r0") = op;
    register const void *r1 __asm__("r1") = arg;
    __asm volatile ("bkpt 0xab" : "+r" (r0) : "r" (r1) : "memory");
    return r0;
}

void sh_puts(const char *s)
{
    semihost(0x04, s);                      /* SYS_WRITE0 */
}

void sh_putu(uint32_t v)
{
    char b[12];
    int i = 11;
    b[i] = 0;
    do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v && i);
    sh_puts(&b[i]);
}

void test_exit(int ok)
{
    sh_puts(ok ? "RESULT: PASS\n" : "RESULT: FAIL\n");
    /* SYS_EXIT: ADP_Stopped_ApplicationExit -> QEMU exit code 0, else 1 */
    semihost(0x18, (const void *)(ok ? 0x20026u : 0x20023u));
    while (1);
}

/*************************** faults ***************************/
static void put_hex(uint32_t v)
{
    char b[11] = "0x00000000";
    for (int i = 9; i >= 2; i--) { b[i] = "0123456789abcdef"[v & 0xf]; v >>= 4; }
    sh_puts(b);
}

void Fault_Handler(void)
{
    sh_puts("FAULT: IPSR=");  put_hex(__get_IPSR());
    sh_puts(" CFSR=");        put_hex(SCB->CFSR);
    sh_puts(" HFSR=");        put_hex(SCB->HFSR);
    sh_puts("\n");
    test_exit(0);
}

/*************************** heap ***************************/
/* used by malloc (kernel side only: the tests never call stdio) */
void *_sbrk(ptrdiff_t incr)
{
    static char *heap = &end;
    char *prev = heap;
    if (heap + incr > (char *)&__HeapLimit) {
        errno = ENOMEM;
        return (void *)-1;
    }
    heap += incr;
    return prev;
}

/*************************** reset ***************************/
void Reset_Handler(void)
{
    for (uint32_t *p = &__bss_start__; p < &__bss_end__; )
        *p++ = 0;
    SCB->CPACR |= (0xFu << 20);             /* enable the FPU (CP10, CP11) */
    SCB->CCR |= SCB_CCR_USERSETMPEND_Msk;   /* tasks may pend TEST_IRQn (STIR) */
    __DSB();
    __ISB();
    NVIC_SetPriority(PendSV_IRQn, 0xFF);    /* as the LPC55S69 start-up does */
    main();
    sh_puts("main returned\n");
    test_exit(0);
}

typedef void (*vector_t)(void);

__attribute__((section(".vectors"), used))
const vector_t vectors[] = {
    (vector_t)&__StackTop,
    Reset_Handler,
    Fault_Handler,      /* NMI */
    Fault_Handler,      /* HardFault */
    Fault_Handler,      /* MemManage */
    Fault_Handler,      /* BusFault */
    Fault_Handler,      /* UsageFault (e.g. stack overflow detected by PSPLIM) */
    Fault_Handler,      /* SecureFault */
    0, 0, 0,
    SVC_Handler,
    Fault_Handler,      /* DebugMon */
    0,
    PendSV_Handler,
    SysTick_Handler,
    Test_IRQHandler,    /* IRQ 0 */
};
