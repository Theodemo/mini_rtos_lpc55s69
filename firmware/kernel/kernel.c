#include <stdlib.h>
#include "kernel.h"
#include "list.h"
#include "syscalls.h"

#ifndef NULL
#define NULL 0
#endif


/*****************************************************************************
 * Global variables
 *****************************************************************************/

static uint32_t id=1;
Task * tsk_running = NULL;	/* pointer to ready task list : the first
                                     node is the running task descriptor */
Task * tsk_prev = NULL;		/* task whose context PendSV must save
                               (NULL: the current context is not saved) */
Task * tsk_sleeping = NULL;	/* pointer to sleeping task list */

static Task * tsk_idle = NULL;		/* idle task, created by sys_os_start */
static Task * tsk_zombie = NULL;	/* killed tasks, freed later */
static int os_started = 0;

/* initial values of a new task context */
#define CONTROL_UNPRIV_PSP      0x3u        /* thread mode: unprivileged, PSP */
#define EXC_RETURN_THREAD_PSP   0xFFFFFFFDu /* back to thread mode on PSP,
                                               no FP frame, secure state */
#define XPSR_THUMB              0x01000000u /* T bit must be set */
#define CTX_WORDS               18          /* CONTROL, EXC_RETURN, R4-R11,
                                               R0-R3, R12, LR, PC, xPSR */

void task_kill();

/*****************************************************************************
 * Internal helpers
 *****************************************************************************/

/* free_zombies
 *   release the memory of killed tasks. Their stack is no longer in use:
 *   the context switch that left them has completed.
 */
static void free_zombies()
{
	Task *t;
	while (tsk_zombie) {
		tsk_zombie = list_remove_head(tsk_zombie, &t);
		free(t->splim);
		free(t);
	}
}

/* switch_to_running
 *   ask PendSV to switch to tsk_running.
 *   from : task whose context is on the CPU and must be saved,
 *          NULL if it must not be saved (killed task, main at start up).
 *   If a switch is already pending (we are preempting before PendSV ran),
 *   tsk_prev already designates the live context, so it is kept.
 */
static void switch_to_running(Task *from)
{
	if (!(SCB->ICSR & SCB_ICSR_PENDSVSET_Msk))
		tsk_prev = from;
	sys_switch_ctx();
}

/* schedule
 *   round robin: the next ready task becomes the running task.
 *   The idle task only runs when no other task is ready.
 */
static void schedule()
{
	Task *cur = tsk_running, *next;

	if (!cur) return;
	next = cur->next;
	while (next == tsk_idle && next != cur)
		next = next->next;
	if (next == cur) return;	/* nothing else to run */

	cur->status = TASK_READY;
	next->status = TASK_RUNNING;
	tsk_running = next;
	switch_to_running(cur);
}

/* remove_running
 *   remove the running task from the ready list, elect the next one and
 *   return the removed task. The ready list is never empty: the idle task
 *   never leaves it.
 */
static Task * remove_running()
{
	Task *t;

	tsk_running = list_remove_head(tsk_running, &t);
	if (tsk_running == tsk_idle && tsk_idle->next != tsk_idle)
		tsk_running = tsk_idle->next;
	tsk_running->status = TASK_RUNNING;
	return t;
}

/* can_block
 *   a task can only be suspended once the OS runs, and never the idle task
 */
static int can_block()
{
	return os_started && tsk_running && tsk_running != tsk_idle;
}

/*****************************************************************************
 * SVC dispatch
 *****************************************************************************/
/* sys_add
 *   test function
 */
int sys_add(int a, int b)
{
    return a+b;
}

/* syscall_dispatch
 *   dispatch syscalls
 *   n      : syscall number
 *   args[] : array of the parameters (4 max)
 */
int32_t svc_dispatch(uint32_t n, uint32_t args[])
{
	int32_t result=-1;

    switch(n) {
      case SVC_ADD:
          result = sys_add((int)args[0], (int)args[1]);
          break;
      case SVC_ALLOC:
          result = (int32_t)malloc((size_t)args[0]);
          break;
      case SVC_FREE:
          free((void *)args[0]);
          result = 0;
          break;
      case SVC_OS_START:
          result = sys_os_start();
          break;
      case SVC_TASK_NEW:
          result = sys_task_new((TaskCode)args[0], args[1]);
          break;
      case SVC_TASK_ID:
          result = sys_task_id();
          break;
      case SVC_TASK_KILL:
          result = sys_task_kill();
          break;
      case SVC_TASK_YIELD:
          result = sys_task_yield();
          break;
      case SVC_TASK_WAIT:
          result = sys_task_wait(args[0]);
          break;
      case SVC_SEM_NEW:
          result = (int32_t)sys_sem_new((int32_t)args[0]);
          break;
      case SVC_SEM_P:
          result = sys_sem_p((Semaphore *)args[0]);
          break;
      case SVC_SEM_V:
          result = sys_sem_v((Semaphore *)args[0]);
          break;
      default:
          break;
    }
    return result;
}

void sys_switch_ctx()
{
	SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; // set PendSV to pending
}

/*****************************************************************************
 * Round robin algorithm
 *****************************************************************************/
#define SYS_TICK  10	// system tick in ms

uint32_t sys_tick_cnt=0;

/* tick_cb
 *   system tick callback: task switching, ...
 */
void sys_tick_cb()
{
	Task *t;
	int n = list_size(tsk_sleeping);

	/* wake up the sleeping tasks whose delay has expired */
	while (n--) {
		tsk_sleeping = list_remove_head(tsk_sleeping, &t);
		t->delay -= SYS_TICK;
		if (t->delay <= 0) {
			t->delay = 0;
			t->status = TASK_READY;
			tsk_running = list_insert_tail(tsk_running, t);
		} else {
			tsk_sleeping = list_insert_tail(tsk_sleeping, t);
		}
	}

	/* time slice, unless the tick preempted another exception
	   (e.g. PendSV in the middle of a context switch) */
	if (SCB->ICSR & SCB_ICSR_RETTOBASE_Msk)
		schedule();
}

void SysTick_Handler(void)
{
	sys_tick_cnt++;

	if (sys_tick_cnt == SYS_TICK) {
		sys_tick_cnt = 0;
		sys_tick_cb();
	}
}

/*****************************************************************************
 * General OS handling functions
 *****************************************************************************/

/* idle task: runs when no other task is ready */
static void idle_code()
{
	while (1)
		__WFI();
}

/* sys_os_start
 *   start the first created task
 */
int32_t sys_os_start()
{
	if (os_started || !tsk_running)
		return -1;

	/* the idle task keeps the ready list from ever being empty */
	if (sys_task_new(idle_code, 0) < 0)
		return -1;
	tsk_idle = tsk_running->prev;		/* last inserted task */

	/* SVC, SysTick and the peripheral interrupts that call the kernel
	   share one priority level, so they never preempt each other while
	   the task lists are updated. PendSV has the lowest priority. */
	NVIC_SetPriority(SVCall_IRQn, KERNEL_IRQ_PRIO);
	NVIC_SetPriority(PendSV_IRQn, 0xFF);

    // Reset BASEPRI
    __set_BASEPRI(0);

	// Set systick reload value to generate 1ms interrupt
    SysTick_Config(SystemCoreClock / 1000U);
	NVIC_SetPriority(SysTick_IRQn, KERNEL_IRQ_PRIO);

	os_started = 1;
	tsk_running->status = TASK_RUNNING;
	switch_to_running(NULL);	/* the context of main is not saved */
    return 0;
}

/*****************************************************************************
 * Task handling functions
 *****************************************************************************/

/* sys_task_new
 *   create a new task :
 *   func      : task code to be run
 *   stacksize : task stack size
 *
 *   Stack frame:
 *      |    xPSR    |
 *      |     PC     |
 *      |     LR     |
 *      |     R12    |    ^
 *      |     R3     |    ^
 *      |     R2     |    | @++
 *      |     R1     |
 *      |     R0     |
 *      +------------+
 *      |     R11    |
 *      |     R10    |
 *      |     R9     |
 *      |     R8     |
 *      |     R7     |
 *      |     R6     |
 *      |     R5     |
 *      |     R4     |
 *      +------------+
 *      | EXC_RETURN |
 *      |   CONTROL  | <- sp
 *      +------------+
 */
int32_t sys_task_new(TaskCode func, uint32_t stacksize)
{
	// get a stack with size multiple of 8 bytes
	uint32_t size = stacksize>96 ? 8*(((stacksize-1)/8)+1) : 96;
	Task *t;
	uint32_t *stack, *sp;
	int i;

	if (!func)
		return -1;

	free_zombies();

	t = (Task *)malloc(sizeof(Task));
	stack = (uint32_t *)malloc(size);
	if (!t || !stack) {
		free(t);
		free(stack);
		return -1;
	}

	/* initial context, read back by PendSV_Handler (startup/svc.s) */
	sp = stack + size/4 - CTX_WORDS;
	sp[0] = CONTROL_UNPRIV_PSP;			/* CONTROL */
	sp[1] = EXC_RETURN_THREAD_PSP;		/* EXC_RETURN */
	for (i = 2; i < 10; i++)
		sp[i] = 0;						/* R4-R11 */
	for (i = 10; i < 15; i++)
		sp[i] = 0;						/* R0-R3, R12 */
	sp[15] = (uint32_t)task_kill;		/* LR: a task that returns is killed */
	sp[16] = (uint32_t)func & ~1u;		/* PC: entry point (T bit cleared) */
	sp[17] = XPSR_THUMB;				/* xPSR */

	t->id = id++;
	t->status = TASK_READY;
	t->sp = sp;
	t->splim = stack;					/* PSPLIM: stack overflow detection */
	t->delay = 0;

	tsk_running = list_insert_tail(tsk_running, t);
    return t->id;
}

/* sys_task_kill
 *   kill oneself
 */
int32_t sys_task_kill()
{
	Task *t;

	if (!can_block())
		return -1;

	free_zombies();
	t = remove_running();
	/* the stack is still the live context: free it later */
	tsk_zombie = list_insert_tail(tsk_zombie, t);
	switch_to_running(NULL);
	return 0;
}

/* sys_task_id
 *   returns id of task
 */
int32_t sys_task_id()
{
	return tsk_running ? (int32_t)tsk_running->id : -1;
}


/* sys_task_yield
 *   run scheduler to switch to another task
 */
int32_t sys_task_yield()
{
	if (!os_started)
		return -1;
	schedule();
    return 0;
}

/* task_wait
 *   suspend the current task until timeout
 */
int32_t sys_task_wait(uint32_t ms)
{
	Task *t;

	if (!can_block())
		return -1;
	if (ms == 0)
		return sys_task_yield();

	t = remove_running();
	t->status = TASK_SLEEPING;
	t->delay = (int32_t)ms;
	tsk_sleeping = list_insert_tail(tsk_sleeping, t);
	switch_to_running(t);
    return 0;
}


/*****************************************************************************
 * Semaphore handling functions
 *****************************************************************************/

/* sys_sem_new
 *   create a semaphore
 *   init    : initial value
 */
Semaphore * sys_sem_new(int32_t init)
{
	Semaphore *sem = (Semaphore *)malloc(sizeof(Semaphore));

	if (sem) {
		sem->count = init;
		sem->waiting = NULL;
	}
    return sem;
}

/* sys_sem_p
 *   take a token
 *   count < 0 gives the number of tasks waiting on the semaphore
 */
int32_t sys_sem_p(Semaphore * sem)
{
	Task *t;

	if (!sem)
		return -1;
	if (sem->count > 0) {
		sem->count--;
		return 0;
	}
	if (!can_block())
		return -1;

	sem->count--;
	t = remove_running();
	t->status = TASK_WAITING;
	sem->waiting = list_insert_tail(sem->waiting, t);
	switch_to_running(t);
	return 0;
}

/* sys_sem_v
 *   release a token
 *   can also be called from an interrupt handler running at KERNEL_IRQ_PRIO
 */
int32_t sys_sem_v(Semaphore * sem)
{
	Task *t;

	if (!sem)
		return -1;

	sem->count++;
	if (sem->count <= 0 && sem->waiting) {
		sem->waiting = list_remove_head(sem->waiting, &t);
		t->status = TASK_READY;
		tsk_running = list_insert_tail(tsk_running, t);
		/* if the CPU was idle, run the woken task right away */
		if (tsk_running == tsk_idle && (SCB->ICSR & SCB_ICSR_RETTOBASE_Msk))
			schedule();
	}
	return 0;
}
