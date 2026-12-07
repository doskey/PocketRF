#include <cp0_platform.h>
#include <cp0_gpio.h>
#include <FreeRTOS.h>
#include <task.h>
#include <cp0_usb_gadget.h>
#include <cp0_cap.h>
#include <cp0_light.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <pwd.h>
#include <unistd.h>

const char* cp0_data_root(void) {
    static char root[512];
    if(root[0] == '\0') {
        const char* env = getenv("POCKETRF_HOME");
        if(env && env[0]) {
            snprintf(root, sizeof(root), "%s", env);
        } else {
            /* The launcher starts us through sudo (hardware access); keep the
             * data in the user's home rather than /root. */
            const char* home = getenv("HOME");
            const char* sudo_user = getenv("SUDO_USER");
            struct passwd* pw = NULL;
            if(geteuid() == 0 && sudo_user && sudo_user[0]) pw = getpwnam(sudo_user);
            if(pw && pw->pw_dir) home = pw->pw_dir;
            const char* base = home && home[0] ? home : "/tmp";
            snprintf(root, sizeof(root), "%s/.pocketrf", base);
            /* Data from before the renames (FilpperApp, then FlipperApp). */
            static const char* const old_names[] = {".flipper", ".filpper"};
            for(size_t i = 0; i < sizeof(old_names) / sizeof(old_names[0]); i++) {
                char old_root[512];
                snprintf(old_root, sizeof(old_root), "%s/%s", base, old_names[i]);
                if(access(root, F_OK) == 0) break;
                if(access(old_root, F_OK) == 0) rename(old_root, root);
            }
        }
        cp0_mkdirs(root);
    }
    return root;
}

void cp0_data_path(char* out, size_t out_size, const char* relative) {
    snprintf(out, out_size, "%s/%s", cp0_data_root(), relative);
}

bool cp0_mkdirs(const char* path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for(char* p = tmp + 1; *p; p++) {
        if(*p == '/') {
            *p = '\0';
            if(mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST;
}

uint64_t cp0_time_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;
}

void cp0_busy_wait_us(uint32_t us) {
    uint64_t end = cp0_time_us() + us;
    while(cp0_time_us() < end) {
    }
}

#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>

void cp0_wait_until_us(uint64_t deadline_us) {
    uint64_t now = cp0_time_us();
    if(deadline_us > now + 250) {
        uint64_t wake = deadline_us - 150;
        struct timespec ts = {.tv_sec = wake / 1000000ull, .tv_nsec = (wake % 1000000ull) * 1000};
        while(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        }
    }
    while(cp0_time_us() < deadline_us) {
    }
}

void cp0_sleep_us(uint64_t us) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ns = (uint64_t)ts.tv_nsec + us * 1000ull;
    ts.tv_sec += ns / 1000000000ull;
    ts.tv_nsec = ns % 1000000000ull;
    while(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
    }
}

bool cp0_pthread_start(void* (*fn)(void*), void* arg, bool realtime, unsigned long* thread_out) {
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_t thread;
    int ret = -1;
    if(realtime && !getenv("POCKETRF_NO_RT")) {
        struct sched_param param = {.sched_priority = 80};
        pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
        pthread_attr_setschedparam(&attr, &param);
        ret = pthread_create(&thread, &attr, fn, arg);
    }
    if(ret != 0) {
        pthread_attr_destroy(&attr);
        pthread_attr_init(&attr);
        ret = pthread_create(&thread, &attr, fn, arg);
    }
    pthread_attr_destroy(&attr);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if(ret != 0) return false;
    if(thread_out) {
        *thread_out = (unsigned long)thread;
    } else {
        pthread_detach(thread);
    }
    return true;
}

void cp0_pthread_join(unsigned long thread) {
    pthread_join((pthread_t)thread, NULL);
}

bool cp0_write_file(const char* path, const char* value) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if(fd < 0) return false;
    size_t len = strlen(value);
    bool ok = write(fd, value, len) == (ssize_t)len;
    close(fd);
    return ok;
}

bool cp0_read_file(const char* path, char* buf, size_t size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if(fd < 0) return false;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if(n < 0) return false;
    buf[n] = '\0';
    while(n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = '\0';
    return true;
}

static char** cp0_argv;

void cp0_platform_set_args(int argc, char** argv) {
    (void)argc;
    cp0_argv = argv;
}

static void cp0_platform_leave(void) {
    if(cp0_crash_hook) cp0_crash_hook(NULL);
    /* hand a borrowed USB controller back to the system's own gadget */
    cp0_gadget_stop();
    cp0_cap_power_off();
    cp0_light_restore_backlight();
    fflush(stdout);
    fflush(stderr);
}

void cp0_platform_exit(int code) {
    cp0_platform_leave();
    _exit(code);
}

void cp0_platform_restart(void) {
    cp0_platform_leave();
    if(cp0_argv) {
        execv("/proc/self/exe", cp0_argv);
        perror("pocketrf: restart failed");
    }
    _exit(0);
}

/* ---- polled "interrupt" hooks ---- */

#define CP0_IRQ_HOOKS 32

static struct {
    Cp0IrqHook hook;
    void* context;
} cp0_irq_hooks[CP0_IRQ_HOOKS];

void cp0_irq_hook_add(Cp0IrqHook hook, void* context) {
    for(int i = 0; i < CP0_IRQ_HOOKS; i++) {
        if(!cp0_irq_hooks[i].hook) {
            cp0_irq_hooks[i].context = context;
            __atomic_store_n(&cp0_irq_hooks[i].hook, hook, __ATOMIC_RELEASE);
            return;
        }
    }
    abort();
}

void cp0_irq_hook_remove(Cp0IrqHook hook, void* context) {
    for(int i = 0; i < CP0_IRQ_HOOKS; i++) {
        if(cp0_irq_hooks[i].hook == hook && cp0_irq_hooks[i].context == context) {
            __atomic_store_n(&cp0_irq_hooks[i].hook, NULL, __ATOMIC_RELEASE);
            cp0_irq_sync();
            return;
        }
    }
}

static void (*volatile cp0_quiet_begin_hook)(void);
static void (*volatile cp0_quiet_end_hook)(void);

void cp0_display_set_quiet_hooks(void (*begin)(void), void (*end)(void)) {
    cp0_quiet_begin_hook = begin;
    cp0_quiet_end_hook = end;
}

void cp0_display_quiet_begin(void) {
    void (*hook)(void) = cp0_quiet_begin_hook;
    if(hook) hook();
}

void cp0_display_quiet_end(void) {
    void (*hook)(void) = cp0_quiet_end_hook;
    if(hook) hook();
}

static void (*volatile cp0_hold_hook)(bool hold);

void cp0_display_set_hold_hook(void (*hook)(bool hold)) {
    cp0_hold_hook = hook;
}

void cp0_display_hold(bool hold) {
    void (*hook)(bool) = cp0_hold_hook;
    if(hook) hook(hold);
}

static bool (*volatile cp0_busy_hook)(void);
static uint32_t (*volatile cp0_flushes_hook)(void);

void cp0_display_set_busy_hooks(bool (*busy)(void), uint32_t (*flushes)(void)) {
    cp0_busy_hook = busy;
    cp0_flushes_hook = flushes;
}

bool cp0_display_busy(void) {
    bool (*hook)(void) = cp0_busy_hook;
    return hook ? hook() : false;
}

uint32_t cp0_display_flushes(void) {
    uint32_t (*hook)(void) = cp0_flushes_hook;
    return hook ? hook() : 0;
}

static void (*volatile cp0_bus_begin_hook)(void);
static void (*volatile cp0_bus_end_hook)(void);

void cp0_display_set_bus_hooks(void (*begin)(void), void (*end)(void)) {
    cp0_bus_begin_hook = begin;
    cp0_bus_end_hook = end;
}

void cp0_display_bus_begin(void) {
    void (*hook)(void) = cp0_bus_begin_hook;
    if(hook) hook();
}

void cp0_display_bus_end(void) {
    void (*hook)(void) = cp0_bus_end_hook;
    if(hook) hook();
}

static volatile bool cp0_irq_busy;
static void* volatile cp0_irq_dispatcher;

void* cp0_self(void) {
    if(cp0_port_is_task) return xTaskGetCurrentTaskHandle();
    return (void*)pthread_self();
}

void cp0_irq_dispatch(void) {
    cp0_irq_busy = true;
    cp0_irq_dispatcher = cp0_self();
    cp0_gpio_poll();
    cp0_irq_hooks_run();
    cp0_irq_dispatcher = NULL;
    cp0_irq_busy = false;
}

void cp0_irq_sync(void) {
    if(cp0_irq_dispatcher == cp0_self()) return; /* unregistering from inside a callback */
    /* Bounded: a hook that blocks on something the caller holds must not hang us. */
    for(int i = 0; cp0_irq_busy && i < 100; i++) {
        if(cp0_port_is_task && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            vTaskDelay(1); /* lets Cp0Irq (highest priority) finish its pass */
        } else {
            cp0_sleep_us(500);
        }
    }
}

void cp0_irq_hooks_run(void) {
    for(int i = 0; i < CP0_IRQ_HOOKS; i++) {
        Cp0IrqHook hook = __atomic_load_n(&cp0_irq_hooks[i].hook, __ATOMIC_ACQUIRE);
        if(hook) hook(cp0_irq_hooks[i].context);
    }
}
