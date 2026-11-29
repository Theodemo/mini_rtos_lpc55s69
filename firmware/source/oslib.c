
#include "oslib.h"
#include "../kernel/syscalls.h"

/*****************************************************************************
 * System call helper
 *
 * The arguments are placed explicitly in r0 and r1, and the result is read
 * back from r0, where SVC_Handler (startup/svc.s) writes it. This does not
 * depend on the compiler keeping the function parameters in r0-r3.
 *****************************************************************************/
#define STR_(x) #x
#define STR(x)  STR_(x)

#define SVC_CALL(n, a0, a1) ({                                          \
    register uint32_t _r0 __asm__("r0") = (uint32_t)(a0);              \
    register uint32_t _r1 __asm__("r1") = (uint32_t)(a1);              \
    __ASM volatile ("svc #" STR(n) : "+r" (_r0) : "r" (_r1) : "memory"); \
    _r0;                                                                \
})

// pour tester
//
int test_add(int a, int b)
{
    return (int)SVC_CALL(SVC_ADD, a, b);
}

/*****************************************************************************
 * Memory allocation functions
 *****************************************************************************/

void* os_alloc(unsigned int req)
{
	return (void *)SVC_CALL(SVC_ALLOC, req, 0);
}

void os_free(void *ptr)
{
	(void)SVC_CALL(SVC_FREE, ptr, 0);
}

/*****************************************************************************
 * General OS handling functions
 *****************************************************************************/

/* os_start
 *   start the first created task
 */
void os_start()
{
	(void)SVC_CALL(SVC_OS_START, 0, 0);
}

/*****************************************************************************
 * Task handling functions
 *****************************************************************************/

/* task_new
 *   create a new task :
 *   func      : task code to be run
 *   stacksize : task stack size
 *   returns the task id
 */
int32_t task_new(TaskCode func, uint32_t stacksize)
{
    return (int32_t)SVC_CALL(SVC_TASK_NEW, func, stacksize);
}

/* task_id
 *   returns id of task
 */
uint32_t task_id()
{
	return SVC_CALL(SVC_TASK_ID, 0, 0);
}

/* task_kill
 *   kill oneself
 *   (also the return address of every task: a task that returns is killed)
 */
void task_kill()
{
	(void)SVC_CALL(SVC_TASK_KILL, 0, 0);
	while (1);	/* not reached */
}

/* task_yield
 *   run scheduler to switch to another task
 */
void task_yield()
{
	(void)SVC_CALL(SVC_TASK_YIELD, 0, 0);
}

/* task_wait
 *   suspend the current task until timeout
 */
void  task_wait(uint32_t ms)
{
	(void)SVC_CALL(SVC_TASK_WAIT, ms, 0);
}

/*****************************************************************************
 * Semaphore handling functions
 *****************************************************************************/

/* sem_new
 *   create a semaphore
 *   init    : initial value
 */
Semaphore * sem_new(int32_t init)
{
    return (Semaphore *)SVC_CALL(SVC_SEM_NEW, init, 0);
}

/* sem_p
 *   take a semaphore
 */
void sem_p(Semaphore * sem)
{
	(void)SVC_CALL(SVC_SEM_P, sem, 0);
}

/* sem_v
 *   release a semaphore
 */
void sem_v(Semaphore * sem)
{
	(void)SVC_CALL(SVC_SEM_V, sem, 0);
}
