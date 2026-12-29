/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2024-2025 OpenMV LLC.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "py/mphal.h"
#include "py/obj.h"

#if MICROPY_PY_LWIP

#include "shared/runtime/softtimer.h"
#include "lwip/timeouts.h"

#if MICROPY_PY_NETWORK_CYW43
#include "lib/cyw43-driver/src/cyw43.h"
#include "pendsv.h"
#endif

#if MICROPY_PY_NETWORK_HALOW_MORSE_MICRO
#include "mm_halow.h"
#include "pendsv.h"
#endif

// Poll lwIP every 64ms by default
#define LWIP_TICK_RATE_MS 64

#if MICROPY_PY_NETWORK_HALOW_MORSE_MICRO
#define HALOW_TICK_RATE_MS 1
#endif

// Soft timer for running lwIP in the background.
static soft_timer_entry_t mp_network_soft_timer;

#if MICROPY_PY_NETWORK_HALOW_MORSE_MICRO
static soft_timer_entry_t mp_halow_soft_timer;
#endif

u32_t sys_now(void) {
    return mp_hal_ticks_ms();
}

// This is called by soft_timer and executes at PendSV level.
static void mp_network_soft_timer_callback(soft_timer_entry_t *self) {
    // Run the lwIP internal updates.
    sys_check_timeouts();

    #if LWIP_NETIF_LOOPBACK
    netif_poll_all();
    #endif

    #if MICROPY_PY_NETWORK_CYW43
    #if CYW43_ENABLE_SAE_HOST
    cyw43_port_sae_timer_tick();
    #endif
    if (cyw43_poll) {
        if (cyw43_sleep != 0) {
            if (--cyw43_sleep == 0) {
                cyw43_poll();
            }
        }
    }
    #endif
}

#if MICROPY_PY_NETWORK_CYW43
// When cyw43_poll stops at CYW43_RX_BUDGET it leaves frames in the chip.  They're read when the
// thread next waits for an event, which means it has consumed what it was given, or after
// CYW43_RX_DEFER_MS at the latest, so a thread that never waits can't stop reception.
#define CYW43_RX_DEFER_MS (1)
static soft_timer_entry_t cyw43_rx_defer_timer;
static bool cyw43_rx_defer_timer_pending;

void cyw43_port_rx_resume(void) {
    if (cyw43_poll && cyw43_state.rx_deferred) {
        pendsv_schedule_dispatch(PENDSV_DISPATCH_CYW43, cyw43_poll);
    }
}

static void cyw43_rx_defer_timer_callback(soft_timer_entry_t *self) {
    cyw43_rx_defer_timer_pending = false;
    cyw43_port_rx_resume();
}

// Called at the end of cyw43_poll if it left frames in the chip.
void cyw43_port_rx_deferred(void) {
    if (!cyw43_rx_defer_timer_pending) {
        cyw43_rx_defer_timer_pending = true;
        soft_timer_static_init(&cyw43_rx_defer_timer, SOFT_TIMER_MODE_ONE_SHOT, 0, cyw43_rx_defer_timer_callback);
        soft_timer_insert(&cyw43_rx_defer_timer, CYW43_RX_DEFER_MS);
    }
}
#endif

#if MICROPY_PY_NETWORK_HALOW_MORSE_MICRO
static void mp_halow_soft_timer_callback(soft_timer_entry_t *self) {
    (void)self;
    if (mm_halow_poll) {
        mm_halow_poll();
    }
}

void mm_halow_schedule_poll(void) {
    if (mm_halow_poll) {
        pendsv_schedule_dispatch(PENDSV_DISPATCH_HALOW, mm_halow_poll);
    }
}
#endif

void mod_network_lwip_init(void) {
    soft_timer_static_init(
        &mp_network_soft_timer,
        SOFT_TIMER_MODE_PERIODIC,
        LWIP_TICK_RATE_MS,
        mp_network_soft_timer_callback
        );

    soft_timer_reinsert(&mp_network_soft_timer, LWIP_TICK_RATE_MS);

    #if MICROPY_PY_NETWORK_HALOW_MORSE_MICRO
    soft_timer_static_init(
        &mp_halow_soft_timer,
        SOFT_TIMER_MODE_PERIODIC,
        HALOW_TICK_RATE_MS,
        mp_halow_soft_timer_callback
        );

    soft_timer_reinsert(&mp_halow_soft_timer, HALOW_TICK_RATE_MS);
    #endif
}

#endif // MICROPY_PY_LWIP
