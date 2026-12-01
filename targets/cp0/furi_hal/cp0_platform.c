#include <cp0_platform.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

const char* cp0_data_root(void) {
    static char root[512];
    if(root[0] == '\0') {
        const char* env = getenv("FILPPER_HOME");
        if(env && env[0]) {
            snprintf(root, sizeof(root), "%s", env);
        } else {
            const char* home = getenv("HOME");
            snprintf(root, sizeof(root), "%s/.filpper", home && home[0] ? home : "/tmp");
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

static char** cp0_argv;

void cp0_platform_set_args(int argc, char** argv) {
    (void)argc;
    cp0_argv = argv;
}

static void cp0_platform_leave(void) {
    if(cp0_crash_hook) cp0_crash_hook(NULL);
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
        perror("filpper: restart failed");
    }
    _exit(0);
}

/* ---- polled "interrupt" hooks ---- */

#define CP0_IRQ_HOOKS 16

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
            return;
        }
    }
}

void cp0_irq_hooks_run(void) {
    for(int i = 0; i < CP0_IRQ_HOOKS; i++) {
        Cp0IrqHook hook = __atomic_load_n(&cp0_irq_hooks[i].hook, __ATOMIC_ACQUIRE);
        if(hook) hook(cp0_irq_hooks[i].context);
    }
}
