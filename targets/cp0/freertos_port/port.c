/*
 * FreeRTOS Kernel V10.5.1 port for the CardputerZero (Linux user space).
 *
 * SPDX-License-Identifier: MIT
 *
 * Based on the FreeRTOS POSIX port (Copyright 2020 Cambridge Consultants Ltd,
 * MIT), kept as port_threads.c. That port gives every task its own pthread
 * and switches tasks by waking one thread and putting another to sleep on a
 * condition variable; critical sections block signals with pthread_sigmask().
 * On the CardputerZero a task switch cost about 30 us and every critical
 * section two system calls.
 *
 * Here all tasks run on one kernel thread, the one that starts the scheduler,
 * each on its own stack, the way FreeRTOS runs on a microcontroller:
 *
 * - A task switch saves the callee-saved registers on the current task's
 *   stack and loads another task's stack pointer (cp0_ctx_switch, below).
 *   No system call, no kernel scheduler.
 * - Interrupts are masked in software. uxCriticalNesting is the mask; the
 *   tick signal arriving while it is set only marks the tick pending, and
 *   leaving the outermost critical section runs it, like an interrupt that
 *   fires when BASEPRI is lowered on the Cortex-M.
 * - The tick is SIGALRM from a POSIX timer aimed at the scheduler's thread
 *   only (SIGEV_THREAD_ID), so other pthreads of the process (HAL helpers,
 *   libraries) never receive it, whatever their signal mask.
 * - The tick handler runs on the interrupted task's stack and may switch to
 *   another task from inside the handler. The interrupted task's signal frame
 *   stays on its stack and returns normally (sigreturn) when the task is
 *   switched back in. A system call the tick interrupted returns EINTR, as
 *   with the POSIX port.
 *
 * Every task still gets a 256 KiB stack (Flipper stack sizes are tuned for a
 * Cortex-M), mapped with a guard page; the FreeRTOS-provided buffer only
 * holds the port's per-task record.
 *
 * Tasks share the kernel thread's C library state. errno is saved and
 * restored across every switch. glibc's per-thread malloc cache is not safe
 * to interrupt and resume in another task, so the allocator runs with the
 * tick masked (cp0_alloc_guard.c). The same holds for any other C library
 * state that is per thread: a FILE stream used by several tasks needs a Furi
 * mutex around it, as it did with the POSIX port.
 */
#include "portmacro.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

#ifndef sigev_notify_thread_id
#define sigev_notify_thread_id _sigev_un._tid
#endif

#define portTASK_STACK_SIZE (256u * 1024u)

typedef struct THREAD {
    void* pvSavedSp; /* cp0_ctx_switch frame */
    void* pvStack; /* mmap'd region, guard page first */
    size_t uxStackSize;
    pdTASK_CODE pxCode;
    void* pvParams;
    UBaseType_t uxCriticalNesting;
} Thread_t;

/* The per-task record lives at the top of the FreeRTOS stack buffer. */
static inline Thread_t* prvGetThreadFromTask(TaskHandle_t xTask) {
    StackType_t* pxTopOfStack = *(StackType_t**)xTask;
    return (Thread_t*)(pxTopOfStack + 1);
}

/* The software interrupt mask (see the top of the file). Only the scheduler
 * thread touches it, from task code and from the tick handler. */
static volatile UBaseType_t uxCriticalNesting = 1; /* masked until the first task runs */
static volatile sig_atomic_t xTickPending;
static volatile BaseType_t xSchedulerRunning;
static Thread_t xMainContext; /* where xPortStartScheduler waits */
static Thread_t* pxCurrentThread;
static timer_t xTickTimer;
static pid_t xSchedulerTid;

__thread int cp0_port_is_task = 0;

#define portCOMPILER_BARRIER() __atomic_signal_fence(__ATOMIC_SEQ_CST)

/*-----------------------------------------------------------*/
/* Context switch.
 *
 * void cp0_ctx_switch(void** ppvSaveSp, void* pvNewSp)
 *   pushes the callee-saved registers, stores sp in *ppvSaveSp, loads
 *   pvNewSp and pops the registers saved there.
 * A new task's frame "returns" into cp0_ctx_start, which calls
 * prvTaskEntry(Thread_t*) with the thread record from a callee-saved
 * register. */

static void prvTaskEntry(Thread_t* pxThread) __attribute__((__noreturn__, __used__));

void cp0_ctx_switch(void** ppvSaveSp, void* pvNewSp);
void cp0_ctx_start(void);

#if defined(__aarch64__)
/* x19-x30 and d8-d15: 20 words, 160 bytes */
#define portCTX_FRAME_WORDS 20
#define portCTX_LR_SLOT 11 /* x30 */
#define portCTX_ARG_SLOT 0 /* x19 */
__asm__(".text\n"
        ".global cp0_ctx_switch\n"
        ".type cp0_ctx_switch, %function\n"
        "cp0_ctx_switch:\n"
        "    sub sp, sp, #160\n"
        "    stp x19, x20, [sp, #0]\n"
        "    stp x21, x22, [sp, #16]\n"
        "    stp x23, x24, [sp, #32]\n"
        "    stp x25, x26, [sp, #48]\n"
        "    stp x27, x28, [sp, #64]\n"
        "    stp x29, x30, [sp, #80]\n"
        "    stp d8, d9, [sp, #96]\n"
        "    stp d10, d11, [sp, #112]\n"
        "    stp d12, d13, [sp, #128]\n"
        "    stp d14, d15, [sp, #144]\n"
        "    mov x9, sp\n"
        "    str x9, [x0]\n"
        "    mov sp, x1\n"
        "    ldp x19, x20, [sp, #0]\n"
        "    ldp x21, x22, [sp, #16]\n"
        "    ldp x23, x24, [sp, #32]\n"
        "    ldp x25, x26, [sp, #48]\n"
        "    ldp x27, x28, [sp, #64]\n"
        "    ldp x29, x30, [sp, #80]\n"
        "    ldp d8, d9, [sp, #96]\n"
        "    ldp d10, d11, [sp, #112]\n"
        "    ldp d12, d13, [sp, #128]\n"
        "    ldp d14, d15, [sp, #144]\n"
        "    add sp, sp, #160\n"
        "    ret\n"
        ".size cp0_ctx_switch, .-cp0_ctx_switch\n"
        ".global cp0_ctx_start\n"
        ".type cp0_ctx_start, %function\n"
        "cp0_ctx_start:\n"
        "    mov x29, #0\n"
        "    mov x30, #0\n"
        "    mov x0, x19\n"
        "    bl prvTaskEntry\n"
        "    brk #0\n"
        ".size cp0_ctx_start, .-cp0_ctx_start\n");
#elif defined(__x86_64__)
/* mxcsr/x87 cw, r15, r14, r13, r12, rbx, rbp, return address: 8 words */
#define portCTX_FRAME_WORDS 8
#define portCTX_LR_SLOT 7
#define portCTX_ARG_SLOT 5 /* rbx */
__asm__(".text\n"
        ".global cp0_ctx_switch\n"
        ".type cp0_ctx_switch, @function\n"
        "cp0_ctx_switch:\n"
        "    pushq %rbp\n"
        "    pushq %rbx\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    pushq %r14\n"
        "    pushq %r15\n"
        "    subq $8, %rsp\n"
        "    stmxcsr (%rsp)\n"
        "    fnstcw 4(%rsp)\n"
        "    movq %rsp, (%rdi)\n"
        "    movq %rsi, %rsp\n"
        "    ldmxcsr (%rsp)\n"
        "    fldcw 4(%rsp)\n"
        "    addq $8, %rsp\n"
        "    popq %r15\n"
        "    popq %r14\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rbx\n"
        "    popq %rbp\n"
        "    ret\n"
        ".size cp0_ctx_switch, .-cp0_ctx_switch\n"
        ".global cp0_ctx_start\n"
        ".type cp0_ctx_start, @function\n"
        "cp0_ctx_start:\n"
        "    xorl %ebp, %ebp\n"
        "    movq %rbx, %rdi\n"
        "    andq $-16, %rsp\n"
        "    call prvTaskEntry\n"
        "    ud2\n"
        ".size cp0_ctx_start, .-cp0_ctx_start\n");
#else
#error "cp0 FreeRTOS port: no context switch for this architecture"
#endif

/*-----------------------------------------------------------*/

static void prvFatalError(const char* pcCall, int iErrno) {
    fprintf(stderr, "%s: %s\n", pcCall, strerror(iErrno));
    abort();
}

static void prvTickInterrupt(void);

/* Run what was held pending while interrupts were masked. Called with
 * uxCriticalNesting == 0; returns with it 0. */
static void prvRunPending(void) {
    while(xTickPending && xSchedulerRunning) {
        uxCriticalNesting = 1;
        portCOMPILER_BARRIER();
        xTickPending = 0;
        prvTickInterrupt();
        portCOMPILER_BARRIER();
        uxCriticalNesting = 0;
        portCOMPILER_BARRIER();
    }
}

/* Switch from pxFrom (the running task) to the task FreeRTOS selected. */
static void prvSwitchTo(Thread_t* pxTo) {
    Thread_t* pxFrom = pxCurrentThread;
    if(pxFrom == pxTo) return;
    int iSavedErrno = errno;
    pxFrom->uxCriticalNesting = uxCriticalNesting;
    pxCurrentThread = pxTo;
    portCOMPILER_BARRIER();
    cp0_ctx_switch(&pxFrom->pvSavedSp, pxTo->pvSavedSp);
    /* back in pxFrom */
    portCOMPILER_BARRIER();
    uxCriticalNesting = pxFrom->uxCriticalNesting;
    errno = iSavedErrno;
}

static void prvSwitchToCurrentTask(void) {
    prvSwitchTo(prvGetThreadFromTask(xTaskGetCurrentTaskHandle()));
}

/*-----------------------------------------------------------*/

portSTACK_TYPE* pxPortInitialiseStack(
    portSTACK_TYPE* pxTopOfStack,
    portSTACK_TYPE* pxEndOfStack,
    pdTASK_CODE pxCode,
    void* pvParameters) {
    Thread_t* pxThread;
    long lPage = sysconf(_SC_PAGESIZE);
    size_t uxSize;
    uint8_t* pucStack;
    void** ppvFrame;

    (void)pxEndOfStack;

    /* The per-task record at the top of the FreeRTOS buffer. */
    pxThread = (Thread_t*)(pxTopOfStack + 1) - 1;
    pxTopOfStack = (portSTACK_TYPE*)pxThread - 1;
    memset(pxThread, 0, sizeof(*pxThread));
    pxThread->pxCode = pxCode;
    pxThread->pvParams = pvParameters;

    uxSize = portTASK_STACK_SIZE + (size_t)lPage;
    pucStack = mmap(
        NULL, uxSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if(pucStack == MAP_FAILED) prvFatalError("mmap", errno);
    /* Guard page: an overflow faults instead of corrupting a neighbour. */
    (void)mprotect(pucStack, (size_t)lPage, PROT_NONE);
    pxThread->pvStack = pucStack;
    pxThread->uxStackSize = uxSize;

    /* Initial frame: cp0_ctx_switch pops it and returns into cp0_ctx_start. */
    ppvFrame = (void**)(pucStack + uxSize) - 2 - portCTX_FRAME_WORDS;
    ppvFrame = (void**)((uintptr_t)ppvFrame & ~(uintptr_t)15);
    memset(ppvFrame, 0, portCTX_FRAME_WORDS * sizeof(void*));
#if defined(__x86_64__)
    ((uint32_t*)ppvFrame)[0] = 0x1f80; /* default MXCSR */
    ((uint16_t*)ppvFrame)[2] = 0x037f; /* default x87 control word */
#endif
    ppvFrame[portCTX_ARG_SLOT] = pxThread;
    ppvFrame[portCTX_LR_SLOT] = (void*)cp0_ctx_start;
    pxThread->pvSavedSp = ppvFrame;
    pxThread->uxCriticalNesting = 0;

    return pxTopOfStack;
}

static void prvTaskEntry(Thread_t* pxThread) {
    /* Entered from a switch, with the critical nesting of the new task (0). */
    uxCriticalNesting = 0;
    portCOMPILER_BARRIER();
    prvRunPending();

    pxThread->pxCode(pxThread->pvParams);

    /* A task must not return: it calls vTaskDelete(NULL) instead. */
    configASSERT(pdFALSE);
    abort();
}

/*-----------------------------------------------------------*/

static void prvTickHandler(int sig) {
    (void)sig;
    int iSavedErrno = errno;
    if(uxCriticalNesting != 0 || !xSchedulerRunning) {
        /* Masked: run it when the critical section ends. */
        xTickPending = 1;
    } else {
        uxCriticalNesting = 1;
        portCOMPILER_BARRIER();
        prvTickInterrupt();
        portCOMPILER_BARRIER();
        uxCriticalNesting = 0;
        portCOMPILER_BARRIER();
        prvRunPending();
    }
    errno = iSavedErrno;
}

static uint64_t prvGetTimeNs(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

static uint64_t prvStartTimeNs;

/* Ticks counted so far. Timer signals do not queue: while the running task
 * sits in a long system call (an SPI transfer, say) several expiries become
 * one signal. The tick catches up to the clock so the tick count keeps real
 * time, as on the Flipper. */
static uint64_t prvTickCount;
#define portMAX_CATCH_UP_TICKS 50u
#define portTICK_NS (1000000000ULL / configTICK_RATE_HZ)

/* The tick "interrupt" body. Runs with uxCriticalNesting == 1, on the stack of
 * the task it interrupted, and may switch tasks before it returns. */
static void prvTickInterrupt(void) {
    uint64_t xExpectedTicks = (prvGetTimeNs() - prvStartTimeNs) / portTICK_NS;
    BaseType_t xSwitch = pdFALSE;
    unsigned uxCaughtUp = 0;

    if(prvTickCount >= xExpectedTicks) return; /* early or duplicate signal */
    do {
        if(xTaskIncrementTick() != pdFALSE) xSwitch = pdTRUE;
        prvTickCount++;
    } while(prvTickCount < xExpectedTicks && ++uxCaughtUp < portMAX_CATCH_UP_TICKS);
    if(prvTickCount < xExpectedTicks) prvTickCount = xExpectedTicks; /* give up on the rest */

#if(configUSE_PREEMPTION == 1)
    if(xSwitch != pdFALSE) {
        vTaskSwitchContext();
        prvSwitchToCurrentTask();
    }
#else
    (void)xSwitch;
#endif
}

static void prvSetupTickSignal(void) {
    struct sigaction sigtick;
    memset(&sigtick, 0, sizeof(sigtick));
    sigtick.sa_handler = prvTickHandler;
    /* The handler may switch tasks and only come back much later: it must not
     * leave the tick blocked in the kernel meanwhile. Reentry is excluded by
     * the software mask instead. No SA_RESTART: a system call the tick
     * interrupted returns EINTR, as with the POSIX port. */
    sigtick.sa_flags = SA_NODEFER;
    sigemptyset(&sigtick.sa_mask);
    if(sigaction(SIGALRM, &sigtick, NULL) == -1) prvFatalError("sigaction", errno);
}

static void prvSetupTimerInterrupt(void) {
    struct sigevent sev;
    struct itimerspec its;
    sigset_t xAlarm;

    memset(&sev, 0, sizeof(sev));
    sev.sigev_notify = SIGEV_THREAD_ID;
    sev.sigev_signo = SIGALRM;
    sev.sigev_notify_thread_id = xSchedulerTid;
    if(timer_create(CLOCK_MONOTONIC, &sev, &xTickTimer) == -1)
        prvFatalError("timer_create", errno);

    prvStartTimeNs = prvGetTimeNs();
    prvTickCount = 0;
    its.it_interval.tv_sec = 0;
    its.it_interval.tv_nsec = (long)portTICK_NS;
    its.it_value = its.it_interval;
    if(timer_settime(xTickTimer, 0, &its, NULL) == -1) prvFatalError("timer_settime", errno);

    /* The scheduler thread takes the tick; make sure it is not blocked. */
    sigemptyset(&xAlarm);
    sigaddset(&xAlarm, SIGALRM);
    pthread_sigmask(SIG_UNBLOCK, &xAlarm, NULL);
}

/*-----------------------------------------------------------*/

portBASE_TYPE xPortStartScheduler(void) {
    Thread_t* pxFirst;

    xSchedulerTid = (pid_t)syscall(SYS_gettid);
    cp0_port_is_task = 1;
    prvSetupTickSignal();

    pxCurrentThread = &xMainContext;
    xMainContext.uxCriticalNesting = 1;
    pxFirst = prvGetThreadFromTask(xTaskGetCurrentTaskHandle());

    uxCriticalNesting = 1;
    xSchedulerRunning = pdTRUE;
    prvSetupTimerInterrupt();

    /* Run the tasks. Comes back here from vPortEndScheduler(). */
    prvSwitchTo(pxFirst);

    cp0_port_is_task = 0;
    return 0;
}

void vPortEndScheduler(void) {
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    timer_settime(xTickTimer, 0, &its, NULL);
    timer_delete(xTickTimer);
    signal(SIGALRM, SIG_IGN);
    xSchedulerRunning = pdFALSE;
    uxCriticalNesting = 1;
    prvSwitchTo(&xMainContext);
}

/*-----------------------------------------------------------*/

/* Other pthreads of the process (HAL helpers) are not tasks and must not use
 * FreeRTOS. Some still log through Furi on rare error paths; their critical
 * sections then leave the scheduler thread's mask alone (as with the POSIX
 * port, they are not excluded from the tasks either). */
void vPortEnterCritical(void) {
    if(!cp0_port_is_task) return;
    uxCriticalNesting++;
    portCOMPILER_BARRIER();
}

void vPortExitCritical(void) {
    if(!cp0_port_is_task) return;
    portCOMPILER_BARRIER();
    if(--uxCriticalNesting == 0) {
        portCOMPILER_BARRIER();
        if(xTickPending) prvRunPending();
    }
}

void vPortDisableInterrupts(void) {
    vPortEnterCritical();
}

void vPortEnableInterrupts(void) {
    vPortExitCritical();
}

portBASE_TYPE xPortSetInterruptMask(void) {
    /* Only the tick is an interrupt here, and it runs masked. */
    return pdTRUE;
}

void vPortClearInterruptMask(portBASE_TYPE xMask) {
    (void)xMask;
}

void vPortYield(void) {
    if(!cp0_port_is_task) {
        /* not a task (see vPortEnterCritical): there is nothing to switch */
        struct timespec ts = {.tv_sec = 0, .tv_nsec = 200000};
        nanosleep(&ts, NULL);
        return;
    }
    vPortEnterCritical();
    vTaskSwitchContext();
    prvSwitchToCurrentTask();
    vPortExitCritical();
}

/* Masks the tick: for code that must not be interrupted half way and resumed
 * in another task, such as the allocator. No-op off the scheduler thread. */
void cp0_port_preempt_disable(void) {
    vPortEnterCritical();
}

void cp0_port_preempt_enable(void) {
    vPortExitCritical();
}

/* glibc's malloc keeps a per-thread cache that it updates without locks. All
 * tasks share one thread here, so a task interrupted inside malloc and another
 * task calling malloc would corrupt it: run the allocator with the tick
 * masked. These definitions replace malloc for the whole process (glibc
 * supports that); other threads go straight through. */
#undef malloc
#undef calloc
extern void* __libc_malloc(size_t size);
extern void __libc_free(void* ptr);
extern void* __libc_calloc(size_t count, size_t size);
extern void* __libc_realloc(void* ptr, size_t size);
extern void* __libc_memalign(size_t alignment, size_t size);
extern void* __libc_valloc(size_t size);
extern void* __libc_pvalloc(size_t size);

void* malloc(size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_malloc(size);
    cp0_port_preempt_enable();
    return p;
}

void free(void* ptr) {
    if(!ptr) return;
    cp0_port_preempt_disable();
    __libc_free(ptr);
    cp0_port_preempt_enable();
}

void* calloc(size_t count, size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_calloc(count, size);
    cp0_port_preempt_enable();
    return p;
}

void* realloc(void* ptr, size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_realloc(ptr, size);
    cp0_port_preempt_enable();
    return p;
}

void* reallocarray(void* ptr, size_t count, size_t size) {
    size_t total;
    if(__builtin_mul_overflow(count, size, &total)) {
        errno = ENOMEM;
        return NULL;
    }
    return realloc(ptr, total);
}

void* memalign(size_t alignment, size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_memalign(alignment, size);
    cp0_port_preempt_enable();
    return p;
}

void* aligned_alloc(size_t alignment, size_t size) {
    return memalign(alignment, size);
}

int posix_memalign(void** out, size_t alignment, size_t size) {
    if(alignment % sizeof(void*) != 0 || (alignment & (alignment - 1)) != 0) return EINVAL;
    int iSavedErrno = errno;
    void* p = memalign(alignment, size);
    errno = iSavedErrno;
    if(!p) return ENOMEM;
    *out = p;
    return 0;
}

void* valloc(size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_valloc(size);
    cp0_port_preempt_enable();
    return p;
}

void* pvalloc(size_t size) {
    cp0_port_preempt_disable();
    void* p = __libc_pvalloc(size);
    cp0_port_preempt_enable();
    return p;
}

/*-----------------------------------------------------------*/

void vPortThreadDying(void* pxTaskToDelete, volatile BaseType_t* pxPendYield) {
    /* The task yields right after and is never switched back in; its stack
     * goes in vPortCancelThread, called from another task. */
    (void)pxTaskToDelete;
    (void)pxPendYield;
}

void vPortCancelThread(void* pxTaskToDelete) {
    Thread_t* pxThread = prvGetThreadFromTask(pxTaskToDelete);
    configASSERT(pxThread != pxCurrentThread);
    if(pxThread->pvStack) {
        munmap(pxThread->pvStack, pxThread->uxStackSize);
        pxThread->pvStack = NULL;
    }
}

unsigned long ulPortGetRunTime(void) {
    struct tms xTimes;
    times(&xTimes);
    return (unsigned long)xTimes.tms_utime;
}
