/* NFC protocol timers (FWT and block-TX) for CardputerZero.
 *
 * The STM32 build uses TIM1/TIM17 one-pulse timers. Here each timer is a
 * monotonic deadline. The IRQ thread fires it, spinning for the last stretch
 * so that the expiry event is on time, and furi_hal_nfc_timer_block_tx_is_running()
 * checks the clock itself so listener busy-waits end exactly at the deadline. */
#include "furi_hal_nfc_chameleon.h"
#include "furi_hal_nfc_i.h"
#include "furi_hal_nfc_tech_i.h"

#include <cp0_nfc.h>

#include <cp0_platform.h>
#include <furi.h>
#include <stdatomic.h>

#define FURI_HAL_NFC_TIMER_SPIN_US (1200u)

typedef enum {
    FuriHalNfcTimerFwt,
    FuriHalNfcTimerBlockTx,
    FuriHalNfcTimerCount,
} FuriHalNfcTimer;

typedef struct {
    atomic_uint_fast64_t deadline_us; /* 0: stopped */
    FuriHalNfcEventInternalType event;
} FuriHalNfcSoftTimer;

static FuriHalNfcSoftTimer furi_hal_nfc_timers[FuriHalNfcTimerCount] = {
    [FuriHalNfcTimerFwt] = {.event = FuriHalNfcEventInternalTypeTimerFwtExpired},
    [FuriHalNfcTimerBlockTx] = {.event = FuriHalNfcEventInternalTypeTimerBlockTxExpired},
};

static bool furi_hal_nfc_timers_hooked = false;

static bool furi_hal_nfc_timer_expire_if_due(FuriHalNfcTimer timer, uint64_t now) {
    FuriHalNfcSoftTimer* t = &furi_hal_nfc_timers[timer];
    uint_fast64_t deadline = atomic_load(&t->deadline_us);
    if(deadline == 0 || now < deadline) return false;
    if(atomic_compare_exchange_strong(&t->deadline_us, &deadline, 0)) {
        furi_hal_nfc_event_set(t->event);
    }
    return true;
}

static void furi_hal_nfc_timers_hook(void* context) {
    UNUSED(context);
    for(size_t i = 0; i < FuriHalNfcTimerCount; i++) {
        uint64_t deadline = atomic_load(&furi_hal_nfc_timers[i].deadline_us);
        if(deadline == 0) continue;
        uint64_t now = cp0_time_us();
        if(deadline > now && deadline - now <= FURI_HAL_NFC_TIMER_SPIN_US) {
            while(now < deadline && atomic_load(&furi_hal_nfc_timers[i].deadline_us)) {
                now = cp0_time_us();
            }
        }
        furi_hal_nfc_timer_expire_if_due(i, now);
    }
}

void furi_hal_nfc_timers_poll(void) {
    const uint64_t now = cp0_time_us();
    for(size_t i = 0; i < FuriHalNfcTimerCount; i++) {
        furi_hal_nfc_timer_expire_if_due(i, now);
    }
}

static int32_t furi_hal_nfc_timer_get_compensation(FuriHalNfcTimer timer) {
    const FuriHalNfcTechBase* current_tech = furi_hal_nfc_tech[furi_hal_nfc.tech];

    if(furi_hal_nfc.mode == FuriHalNfcModePoller) {
        const FuriHalNfcPollerCompensation* comp = &current_tech->poller.compensation;
        if(timer == FuriHalNfcTimerFwt)
            return comp->fwt;
        else if(timer == FuriHalNfcTimerBlockTx)
            return comp->fdt;

    } else if(furi_hal_nfc.mode == FuriHalNfcModeListener) {
        const FuriHalNfcListenerCompensation* comp = &current_tech->listener.compensation;
        if(timer == FuriHalNfcTimerBlockTx) return comp->fdt;
    }

    return 0;
}

static void furi_hal_nfc_timer_start_us(FuriHalNfcTimer timer, uint32_t time_us) {
    atomic_store(&furi_hal_nfc_timers[timer].deadline_us, cp0_time_us() + (time_us ? time_us : 1));
}

static void furi_hal_nfc_timer_start_fc(FuriHalNfcTimer timer, uint32_t time_fc) {
    const int32_t comp_fc = furi_hal_nfc_timer_get_compensation(timer);
    // Not starting the timer if the compensation value is greater than the requested delay
    if(comp_fc >= (int32_t)time_fc) return;
    uint64_t us = ((uint64_t)(time_fc - comp_fc) * 1000000ull) / FURI_HAL_NFC_CARRIER_HZ;
    furi_hal_nfc_timer_start_us(timer, (uint32_t)us);
}

static void furi_hal_nfc_timer_stop(FuriHalNfcTimer timer) {
    atomic_store(&furi_hal_nfc_timers[timer].deadline_us, 0);
}

void furi_hal_nfc_timers_init(void) {
    for(size_t i = 0; i < FuriHalNfcTimerCount; i++) {
        furi_hal_nfc_timer_stop(i);
    }
    if(!furi_hal_nfc_timers_hooked) {
        cp0_irq_hook_add(furi_hal_nfc_timers_hook, NULL);
        furi_hal_nfc_timers_hooked = true;
    }
}

void furi_hal_nfc_timers_deinit(void) {
    for(size_t i = 0; i < FuriHalNfcTimerCount; i++) {
        furi_hal_nfc_timer_stop(i);
    }
    if(furi_hal_nfc_timers_hooked) {
        cp0_irq_hook_remove(furi_hal_nfc_timers_hook, NULL);
        furi_hal_nfc_timers_hooked = false;
    }
}

void furi_hal_nfc_timer_fwt_start(uint32_t time_fc) {
    if(furi_hal_nfc_cu_enabled) return;
    furi_hal_nfc_timer_start_fc(FuriHalNfcTimerFwt, time_fc);
}

void furi_hal_nfc_timer_fwt_stop(void) {
    furi_hal_nfc_timer_stop(FuriHalNfcTimerFwt);
}

void furi_hal_nfc_timer_block_tx_start(uint32_t time_fc) {
    if(furi_hal_nfc_cu_enabled) {
        furi_hal_nfc_cu_block_tx_start();
        return;
    }
    furi_hal_nfc_timer_start_fc(FuriHalNfcTimerBlockTx, time_fc);
}

void furi_hal_nfc_timer_block_tx_start_us(uint32_t time_us) {
    if(furi_hal_nfc_cu_enabled) {
        furi_hal_nfc_cu_block_tx_start();
        return;
    }
    furi_hal_nfc_timer_start_us(FuriHalNfcTimerBlockTx, time_us);
}

void furi_hal_nfc_timer_block_tx_stop(void) {
    furi_hal_nfc_timer_stop(FuriHalNfcTimerBlockTx);
}

bool furi_hal_nfc_timer_block_tx_is_running(void) {
    if(furi_hal_nfc_cu_enabled) return false;
    if(atomic_load(&furi_hal_nfc_timers[FuriHalNfcTimerBlockTx].deadline_us) == 0) return false;
    return !furi_hal_nfc_timer_expire_if_due(FuriHalNfcTimerBlockTx, cp0_time_us());
}
