#ifndef _SYSCALLS_H_
#define _SYSCALLS_H_

/* SVC numbers shared by the user library (source/oslib.c) and the kernel
 * dispatcher (kernel/kernel.c). The number is the immediate value of the
 * "svc #n" instruction, read back by SVC_Handler (startup/svc.s).
 * Plain #defines (not an enum) so that they can be stringified in inline asm.
 */
#define SVC_ADD         0
#define SVC_ALLOC       1
#define SVC_FREE        2
#define SVC_OS_START    3
#define SVC_TASK_NEW    4
#define SVC_TASK_ID     5
#define SVC_TASK_KILL   6
#define SVC_TASK_YIELD  7
#define SVC_TASK_WAIT   8
#define SVC_SEM_NEW     9
#define SVC_SEM_P       10
#define SVC_SEM_V       11

#endif
