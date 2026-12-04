/* Exercise the loader's signal/join path and self-releasing service workers. */
#include <furi.h>
#include <core/thread_list.h>
#include <stdatomic.h>
#include <string.h>

static atomic_uint states;
static atomic_bool released;

static void on_state(FuriThread* thread, FuriThreadState state, void* context) {
    static const FuriThreadState order[] = {
        FuriThreadStateStarting, FuriThreadStateRunning,
        FuriThreadStateStopping, FuriThreadStateStopped};
    unsigned n = atomic_fetch_add(&states, 1);
    furi_check(n < COUNT_OF(order) && state == order[n]);
    furi_check(furi_thread_get_state(thread) == state);
    if(state == FuriThreadStateStopped) {
        furi_check(furi_thread_get_return_code(thread) == 42);
        if(context) furi_thread_free(thread);
        else furi_delay_tick(1); // A waiting joiner must also wait for this callback.
        atomic_store(&released, true);
    }
}

static bool wake(uint32_t signal, void* arg, void* context) {
    furi_check(signal == FuriSignalExit);
    furi_thread_resume(context);
    return true;
}

static int32_t worker(void* arg) {
    FuriThread* self = furi_thread_get_current();
    furi_check(!strcmp(furi_thread_get_appid(self), "lifecycle"));
    if(arg) {
        furi_thread_set_signal_callback(self, wake, self);
        furi_thread_suspend(self);
        furi_thread_set_signal_callback(self, NULL, NULL);
    }
    return 42;
}

static int32_t run(void* arg) {
    furi_check(furi_kernel_lock() == 0);
    furi_check(furi_kernel_lock() == 1);
    furi_check(furi_kernel_restore_lock(0) == 0);
    furi_check(furi_kernel_unlock() == 0);

    FuriThreadList* list = furi_thread_list_alloc();
    FuriThread* t = furi_thread_alloc_ex("child", 4096, worker, list);
    furi_thread_set_state_callback(t, on_state);
    furi_thread_start(t);
    while(!furi_thread_is_suspended(t))
        furi_delay_tick(1);
    furi_check(furi_thread_enumerate(list));
    FuriThreadListItem* item = furi_thread_list_get_or_insert(list, t);
    furi_check(item->state && !strcmp(item->state, "Suspended"));
    furi_check(furi_thread_signal(t, FuriSignalExit, NULL));
    furi_check(furi_thread_join(t));
    furi_check(atomic_load(&released) && atomic_load(&states) == 4);
    furi_thread_free(t);
    furi_check(!strcmp(item->name, "child") && !strcmp(item->app_id, "lifecycle"));
    furi_check(furi_thread_enumerate(list));
    furi_thread_list_free(list);

    atomic_store(&released, false);
    atomic_store(&states, 0);
    t = furi_thread_alloc_ex("self-free", 4096, worker, NULL);
    furi_thread_set_state_context(t, &released);
    furi_thread_set_state_callback(t, on_state);
    furi_thread_start(t);
    while(!atomic_load(&released))
        furi_delay_tick(1);
    // Joining the next child ensures the reaper finished the previous callback.
    t = furi_thread_alloc_ex("barrier", 4096, worker, NULL);
    furi_thread_start(t);
    furi_check(furi_thread_join(t));
    furi_thread_free(t);
    exit(EXIT_SUCCESS);
}

static int32_t scrub(void* arg) {
    furi_background();
    return 0;
}

int main(void) {
    furi_init();
    furi_thread_start(furi_thread_alloc_service("Scrub", 4096, scrub, NULL));
    FuriThread* parent = furi_thread_alloc_ex("Lifecycle", 4096, run, NULL);
    furi_thread_set_appid(parent, "lifecycle");
    furi_thread_start(parent);
    furi_run();
    return 1;
}
