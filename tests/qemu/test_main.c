/* Kernel tests run on QEMU mps2-an505 (Cortex-M33). Build one image per
 * scenario with -DTEST=1..4. Each scenario ends with "RESULT: PASS" or
 * "RESULT: FAIL" (QEMU exit code 0 or 1). A scenario that hangs is a failure
 * (the script runs QEMU with a timeout).
 *
 * The tasks print with semihosting only (sh_puts), never with stdio, so the
 * heap is only used by the kernel.
 */
#include <string.h>
#include "board.h"
#include "oslib.h"
#include "../../firmware/kernel/kernel.h"
#include "../../firmware/kernel/list.h"

extern Task *tsk_running, *tsk_sleeping;

/*****************************************************************************/
#if TEST == 1
/* Preemptive round robin: the workers never yield, so all of them can only
 * progress if the SysTick time slice switches between them. Also checks the
 * task ids.
 */
volatile uint32_t cnt[8];

void worker(void)
{
    uint32_t id = task_id();
    while (1) {
        cnt[id & 7]++;
        for (volatile int k = 0; k < 2000; k++);
        if (cnt[1] > 300 && cnt[2] > 300 && cnt[3] > 300) {
            sh_puts("round robin: counts ");
            sh_putu(cnt[1]); sh_puts(" "); sh_putu(cnt[2]); sh_puts(" ");
            sh_putu(cnt[3]); sh_puts("\n");
            test_exit(cnt[0] == 0 && cnt[4] == 0);
        }
    }
}

int main(void)
{
    int ok = task_new(worker, 1024) == 1
          && task_new(worker, 1024) == 2
          && task_new(worker, 1024) == 3
          && test_add(8, 7) == 15;
    if (!ok) test_exit(0);
    os_start();
    return 0;
}
#endif

/*****************************************************************************/
#if TEST == 2
/* task_wait, task_yield, explicit task_kill and implicit kill when a task
 * returns; the memory of killed tasks is reused.
 */
volatile int a_cnt, b_cnt, b_at_a[6], killed_ran, respawned;

void sleeper(void)
{
    for (int i = 0; i < 5; i++) {
        b_at_a[i] = b_cnt;
        task_wait(30);
    }
    b_at_a[5] = b_cnt;
    a_cnt = 5;
    /* returns: killed through the LR set by sys_task_new */
}

void suicide(void)
{
    task_kill();
    killed_ran = 1;              /* must never run */
}

void late(void)
{
    respawned = 1;
}

void busy(void)
{
    int spawned = 0;
    while (1) {
        b_cnt++;
        if ((b_cnt & 0xff) == 0)
            task_yield();
        if (a_cnt == 5 && !spawned) {
            spawned = 1;
            task_new(late, 512);     /* frees the zombies, reuses memory */
        }
        if (respawned) {
            /* let "late" finish returning (it is killed on return) */
            for (int t = 0; t < 10 && list_size(tsk_running) != 2; t++)
                task_yield();
            int progress = 1;
            for (int i = 0; i < 5; i++)
                if (b_at_a[i + 1] <= b_at_a[i]) progress = 0;
            /* left in the ready list: busy + idle; nobody sleeping */
            int lists_ok = list_size(tsk_running) == 2 && tsk_sleeping == NULL;
            sh_puts("wait/kill: busy progressed while sleeping: ");
            sh_putu(progress); sh_puts(", lists ok: "); sh_putu(lists_ok);
            sh_puts("\n");
            test_exit(progress && lists_ok && !killed_ran);
        }
    }
}

int main(void)
{
    task_new(sleeper, 512);
    task_new(suicide, 512);
    task_new(busy, 1024);
    os_start();
    return 0;
}
#endif

/*****************************************************************************/
#if TEST == 3
/* Semaphores: producer/consumer, and a mutex under contention (the critical
 * section is long enough to be preempted, so other tasks block on it).
 */
#define N_ITEMS   20
#define N_LOCKS   200

Semaphore *items, *mutex;
volatile int produced, consumed, shared, in_cs, violation, lockers_done;

void producer(void)
{
    for (int i = 0; i < N_ITEMS; i++) {
        produced++;
        sem_v(items);
        if (i % 3 == 0)
            task_wait(20);
    }
}

void consumer(void)
{
    for (int i = 0; i < N_ITEMS; i++) {
        sem_p(items);
        consumed++;
        if (consumed > produced)
            violation = 1;
    }
}

void locker(void)
{
    for (int i = 0; i < N_LOCKS; i++) {
        sem_p(mutex);
        if (++in_cs != 1)
            violation = 2;
        int v = shared;
        for (volatile int k = 0; k < 300; k++);
        shared = v + 1;
        in_cs--;
        sem_v(mutex);
    }
    lockers_done++;
}

void checker(void)
{
    while (1) {
        task_wait(50);
        if (consumed == N_ITEMS && lockers_done == 3) {
            sh_puts("semaphores: shared=");  sh_putu(shared);
            sh_puts(" violation=");          sh_putu(violation);
            sh_puts("\n");
            test_exit(shared == 3 * N_LOCKS && !violation
                      && items->count == 0 && items->waiting == NULL
                      && mutex->count == 1 && mutex->waiting == NULL);
        }
    }
}

int main(void)
{
    items = sem_new(0);
    mutex = sem_new(1);
    task_new(consumer, 512);
    task_new(producer, 512);
    task_new(locker, 512);
    task_new(locker, 512);
    task_new(locker, 512);
    task_new(checker, 512);
    os_start();
    return 0;
}
#endif

/*****************************************************************************/
#if TEST == 4
/* VFS (device/vfs.c) with two test devices:
 *   /dev/test : the read-only text device of the course
 *   /dev/btn  : blocking read woken by an interrupt, like /dev/swuser
 * The "button" is pressed by a task that pends TEST_IRQn; the ISR calls
 * sys_sem_v directly, as on_swuser_cb does on the board.
 */
#include "vfs.h"

extern FileObject *opened_fds[];
extern Semaphore *vfs_mutex;

static int test_init(Device *dev) { dev->mutex = sem_new(1); return dev->mutex != NULL; }
static int test_open(FileObject *f) { return (f->flags & O_READ) != 0; }
static int test_close(FileObject *f) { (void)f; return 1; }
static int test_read(FileObject *f, void *buf, size_t len)
{
    const char *file = "ceci est un test\r\n";
    int n = f->offset < strlen(file) ? (int)(strlen(file) - f->offset) : 0;
    n = n < (int)len ? n : (int)len;
    sem_p(f->dev->mutex);
    memcpy(buf, file + f->offset, n);
    f->offset += n;
    sem_v(f->dev->mutex);
    return n;
}
Device dev_test = { .name = "test", .init = test_init, .open = test_open,
                    .close = test_close, .read = test_read };

static int btn_init(Device *dev)
{
    dev->mutex = sem_new(1);
    dev->sem_read = sem_new(0);
    return dev->mutex && dev->sem_read;
}
static int btn_read(FileObject *f, void *buf, size_t len)
{
    if (len < 4) return 0;
    sem_p(f->dev->sem_read);
    *(uint32_t *)buf = 1;
    return 4;
}
Device dev_btn = { .name = "btn", .init = btn_init, .open = test_open,
                   .close = test_close, .read = btn_read };

Device *device_table[] = { &dev_test, &dev_btn, NULL };

volatile int pressed, woken_after_press;

void Test_IRQHandler(void)
{
    Semaphore *sem = dev_btn.sem_read;
    if (sem && sem->count < 0)
        sys_sem_v(sem);
}

void presser(void)
{
    task_wait(40);
    pressed = 1;
    NVIC->STIR = TEST_IRQn;         /* software-triggered interrupt */
    while (1)
        task_wait(1000);
}

void reader(void)
{
    char buf[32] = {0};
    int ok = 1, n;
    int fd = open("/dev/test", O_READ);

    n = read(fd, buf, sizeof(buf) - 1);
    ok &= fd >= 0 && n == 18 && !strcmp(buf, "ceci est un test\r\n");
    lseek(fd, 5);
    memset(buf, 0, sizeof(buf));
    n = read(fd, buf, 3);
    ok &= n == 3 && !strcmp(buf, "est");
    ok &= write(fd, buf, 1) == -1;           /* opened read-only */
    ok &= close(fd) == 0 && close(fd) == -1;
    ok &= open("/dev/none", O_READ) == -1;
    ok &= open("/tmp/test", O_READ) == -1;
    sh_puts("vfs: file operations ok: "); sh_putu(ok); sh_puts("\n");

    uint32_t v = 0;
    int bfd = open("/dev/btn", O_READ);
    n = read(bfd, &v, 4);                     /* blocks until the "press" */
    woken_after_press = pressed;
    sh_puts("vfs: button read returned after the press: ");
    sh_putu(woken_after_press); sh_puts("\n");
    ok &= bfd >= 0 && n == 4 && v == 1 && woken_after_press && close(bfd) == 0;
    test_exit(ok);
}

int main(void)
{
    /* what dev_init() (device/target.c) does on the board */
    for (int i = 0; device_table[i]; i++)
        device_table[i]->init(device_table[i]);
    for (int i = 0; i < MAX_OPENED_FDS; i++)
        opened_fds[i] = NULL;
    vfs_mutex = sem_new(1);

    NVIC_SetPriority(TEST_IRQn, KERNEL_IRQ_PRIO);
    NVIC_EnableIRQ(TEST_IRQn);

    task_new(reader, 1024);
    task_new(presser, 512);
    os_start();
    return 0;
}
#endif
