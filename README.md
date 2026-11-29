# Mini RTOS for the NXP LPC55S69 (Cortex-M33)

*[Version française](README.fr.md)*

A small preemptive operating system for the **LPCXpresso55S69** board (Arm Cortex-M33, MCUXpresso): tasks with their own stacks, a round-robin scheduler, system calls through `svc`, context switching in `PendSV`, semaphores, sleeping tasks, and a Unix-like device layer (`open` / `read` / `write` on `/dev/...`) with interrupt-driven drivers.

> **How this project was made.** It started from the skeleton of the operating systems lab at ENIB (start-up code, `SVC` / `PendSV` handlers, task lists and examples provided by the teaching staff). After the course, the kernel, the system call library, the virtual file system and the drivers were completed. Everything is tested on QEMU (see [Tests](#tests)). It has not been run on the physical board yet.

![Task stack and context switch](docs/img/context_switch.png)

## Features

- **Tasks** run in unprivileged thread mode on their own stack (PSP). Each stack is protected by **PSPLIM**: an overflow raises a fault instead of corrupting memory.
- **Preemptive round robin**: SysTick at 1 ms and a 10 ms time slice. An idle task (`WFI`) only runs when no other task is ready.
- **System calls** (`svc #n`): the user library (`source/oslib.c`) passes the arguments in R0–R3 and `svc_dispatch` runs the kernel function in handler mode.
- **Context switch** in `PendSV_Handler`, at the lowest priority: it saves R4–R11, `CONTROL` and `EXC_RETURN` on the task stack and restores the next task.
- **Blocking services**: `task_wait(ms)`, `task_yield()`, `task_kill()` (a task that returns is killed automatically), semaphores `sem_p` / `sem_v`.
- **Safe concurrency**: SVC, SysTick and the driver interrupts share one priority level, so they never preempt each other while the task lists change. A switch requested while another one is pending is handled correctly.
- **Virtual file system** (`device/vfs.c`): `open`, `close`, `read`, `write`, `ioctl`, `lseek` on a device table.
- **Drivers** (`device/target.c`): `/dev/test` (text file), `/dev/leds` (RGB LED), `/dev/swuser` (user button: `read` blocks the task until the button interrupt wakes it up).

## System calls

| `svc` | User function | Kernel function |
|---|---|---|
| 0 | `test_add(a, b)` | `sys_add` |
| 1, 2 | `os_alloc(size)`, `os_free(ptr)` | `malloc`, `free` |
| 3 | `os_start()` | `sys_os_start` |
| 4 | `task_new(func, stacksize)` | `sys_task_new` |
| 5 | `task_id()` | `sys_task_id` |
| 6 | `task_kill()` | `sys_task_kill` |
| 7 | `task_yield()` | `sys_task_yield` |
| 8 | `task_wait(ms)` | `sys_task_wait` |
| 9 | `sem_new(init)` | `sys_sem_new` |
| 10, 11 | `sem_p(sem)`, `sem_v(sem)` | `sys_sem_p`, `sys_sem_v` |

## Repository layout

```
firmware/                MCUXpresso project for the LPCXpresso55S69
  kernel/kernel.c        scheduler, tasks, semaphores, system call dispatcher
  kernel/list.c          circular doubly linked task lists
  kernel/syscalls.h      system call numbers
  source/oslib.c         user-side library (svc calls)
  source/main.c          examples MAIN_TEST, MAIN_EX1 ... MAIN_EX11
  startup/svc.s          SVC_Handler and PendSV_Handler (assembly)
  device/vfs.c           virtual file system
  device/target.c        drivers: /dev/test, /dev/leds, /dev/swuser
tests/qemu/              kernel tests on QEMU (Cortex-M33)
docs/                    figure and the script that draws it
```

## Build and run on the board

1. Import `firmware/` into MCUXpresso IDE (*File > Import > Existing Projects into Workspace*).
2. Pick an example at the top of `source/main.c` (`#define MAIN_EX1` … `MAIN_EX11`): round robin, semaphores, mutex, LEDs, blocking button read, etc.
3. Build, flash the LPCXpresso55S69 and open the semihosting console.

## Tests

`tests/qemu/run_tests.sh` does two things:

1. It compiles every kernel, library, VFS, driver and start-up source of the project against the real NXP headers.
2. It runs four scenarios on QEMU's `mps2-an505` machine, a Cortex-M33 in secure state like the LPC55S69. Each scenario is built at `-O0` and at `-O2`.

```bash
# needs arm-none-eabi-gcc and qemu-system-arm (>= 7.2) in PATH
bash tests/qemu/run_tests.sh
```

| Scenario | What it checks | Result |
|---|---|---|
| Round robin | 3 tasks that never yield all make progress | PASS (-O0, -O2) |
| `task_wait` / `task_yield` / `task_kill` | other tasks run while one sleeps, explicit kill, kill on return, memory reused | PASS (-O0, -O2) |
| Semaphores | producer/consumer, mutex shared by 3 tasks: 600 increments, no overlap | PASS (-O0, -O2) |
| VFS + interrupt | `open`/`read`/`lseek`/`close` and error cases, `read` blocked until an interrupt wakes it | PASS (-O0, -O2) |

The LEDs and the real button can only be checked on the board.

## Limitations

- Pure round robin, no task priorities.
- The FPU registers S16–S31 are not saved on a context switch, so only one task at a time should use floating point.
- `malloc` is shared by the kernel and the C library. Calling `printf` from several tasks at once is not protected.
- A button press with no task waiting in `read` is ignored.

## Credits

Théo de Morais. Lab skeleton (start-up code, handlers, task lists, examples) by the ENIB teaching staff. Kernel, system calls, VFS and drivers completed after the course. NXP MCUXpresso SDK and CMSIS keep their own licences.
