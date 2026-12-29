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
#ifndef MICROPY_INCLUDED_ALIF_CYW43_CONFIGPORT_H
#define MICROPY_INCLUDED_ALIF_CYW43_CONFIGPORT_H

// The board-level config will be included here, so it can set some CYW43 values.
#include "extmod/mpbthci.h"
#include "extmod/cyw43_config_common.h"

#ifndef static_assert
#define static_assert(expr, msg)        typedef int static_assert_##__LINE__[(expr) ? 1 : -1]
#endif

// A board can set this to 0 to use SDIO.
#ifndef CYW43_USE_SPI
#define CYW43_USE_SPI                   (1)
#endif

// For SDIO, whether WLAN interrupts use the WL_HOST_WAKE pin (1) or the SDIO bus (0).
#ifndef MICROPY_HW_CYW43_USE_WL_HOST_WAKE
#define MICROPY_HW_CYW43_USE_WL_HOST_WAKE (0)
#endif

#define CYW43_ENABLE_BLUETOOTH_OVER_UART (1)
#define CYW43_LWIP                      (1)
#define CYW43_USE_STATS                 (0)
#define CYW43_PRINTF(...)               mp_printf(MP_PYTHON_PRINTER, __VA_ARGS__)

#if 0
#define CYW43_VERBOSE_DEBUG             (1)
#define CYW43_VDEBUG(...)               mp_printf(MP_PYTHON_PRINTER, __VA_ARGS__)
#define CYW43_DEBUG(...)                mp_printf(MP_PYTHON_PRINTER, __VA_ARGS__)
#define CYW43_INFO(...)                 mp_printf(MP_PYTHON_PRINTER, __VA_ARGS__)
#define CYW43_WARN(...)                 mp_printf(MP_PYTHON_PRINTER, __VA_ARGS__)
#endif

#define CYW43_CLEAR_SDIO_INT            (1)

// The WLAN interrupt is disabled when it fires, until the next cyw43_poll.  With SDIO it must be
// enabled again here, otherwise nothing wakes the CPU when the chip is ready for more packets.
#if CYW43_USE_SPI
#define CYW43_SDPCM_SEND_COMMON_WAIT    __WFE()
#elif MICROPY_HW_CYW43_USE_WL_HOST_WAKE
#define CYW43_SDPCM_SEND_COMMON_WAIT    do { cyw43_wl_host_wake_irq_enable(); __WFE(); } while (0)
#else
#define CYW43_SDPCM_SEND_COMMON_WAIT    do { cyw43_sdio_set_irq(true); __WFE(); } while (0)
#endif
#define CYW43_DO_IOCTL_WAIT             // __WFE()

#define cyw43_hal_uart_set_baudrate     mp_bluetooth_hci_uart_set_baudrate
#define cyw43_hal_uart_write            mp_bluetooth_hci_uart_write
#define cyw43_hal_uart_readchar         mp_bluetooth_hci_uart_readchar

#define CYW43_PIN_WL_REG_ON             pin_WL_REG_ON
#if CYW43_USE_SPI
#define CYW43_PIN_WL_IRQ                pin_WL_IRQ
#elif MICROPY_HW_CYW43_USE_WL_HOST_WAKE
#define CYW43_PIN_WL_HOST_WAKE          pin_WL_HOST_WAKE
#else
#define CYW43_PIN_WL_SDIO_1             pin_WL_SDIO_D1
#endif

#define CYW43_PIN_BT_REG_ON             pin_BT_REG_ON
#define CYW43_PIN_BT_HOST_WAKE          pin_BT_HOST_WAKE
#define CYW43_PIN_BT_DEV_WAKE           pin_BT_DEV_WAKE
#define CYW43_PIN_BT_CTS                pin_BT_UART_CTS

#define cyw43_schedule_internal_poll_dispatch(func) pendsv_schedule_dispatch(PENDSV_DISPATCH_CYW43, func)

void cyw43_post_poll_hook(void);

#undef cyw43_hal_pin_config // mp_hal_pin_config on alif port is not API compatible

static inline void cyw43_hal_pin_config(mp_hal_pin_obj_t pin, uint32_t mode, uint32_t pull, uint32_t alt) {
    if (mode == MP_HAL_PIN_MODE_INPUT) {
        mp_hal_pin_input(pin);
    } else {
        mp_hal_pin_output(pin);
    }
}
static inline void cyw43_hal_pin_config_irq_falling(mp_hal_pin_obj_t pin, bool enable) {
    // Only used for WL_IRQ (SPI) and WL_HOST_WAKE (SDIO) which are low-level triggered: the cyw43 holds the line low
    // while it has pending frames.
    if (enable) {
        gpio_interrupt_set_level_trigger(pin->gpio, pin->pin);
        gpio_interrupt_set_polarity_low(pin->gpio, pin->pin);
        gpio_enable_interrupt(pin->gpio, pin->pin);
        gpio_unmask_interrupt(pin->gpio, pin->pin);
    } else {
        gpio_mask_interrupt(pin->gpio, pin->pin);
        gpio_disable_interrupt(pin->gpio, pin->pin);
    }
}

// With SDIO, read at most this many received data frames per cyw43_poll, then let the thread run
// before reading more (see cyw43_port_rx_resume).  Without a limit, a flood of received frames
// starves the thread, so it can't consume them and they're dropped after the work of reading
// them.  With UDP at 100Mbit/s offered this raises what's received from 28 to 94Mbit/s.
#if !CYW43_USE_SPI && !defined(CYW43_RX_BUDGET)
#define CYW43_RX_BUDGET (2)
#endif

void cyw43_wl_host_wake_irq_enable(void);
void cyw43_port_rx_deferred(void);
extern void cyw43_post_poll_hook(void);
#define CYW43_POST_POLL_HOOK cyw43_post_poll_hook();

// The CYW55500 firmware leaves the WPA3 SAE exchange to the host, which does it with mbedTLS.
#if CYW43_CHIP_55500 && MICROPY_SSL_MBEDTLS
#define CYW43_ENABLE_SAE_HOST           (1)
#define CYW43_SAE_SCHEDULE_WORK()       cyw43_port_sae_schedule_work()
#define CYW43_SAE_SCHEDULE_WORK_AFTER_MS(ms) cyw43_port_sae_schedule_work_after_ms(ms)
void cyw43_port_sae_schedule_work(void);
void cyw43_port_sae_schedule_work_after_ms(uint32_t ms);
void cyw43_port_sae_timer_tick(void);
int cyw43_hal_random(void *ctx, unsigned char *buf, size_t len);
#endif

#define cyw43_bluetooth_controller_init mp_bluetooth_hci_controller_init
#define cyw43_bluetooth_controller_deinit mp_bluetooth_hci_controller_deinit
#define cyw43_bluetooth_controller_sleep_maybe mp_bluetooth_hci_controller_sleep_maybe
#define cyw43_bluetooth_controller_woken mp_bluetooth_hci_controller_woken
#define cyw43_bluetooth_controller_wakeup mp_bluetooth_hci_controller_wakeup

#endif // MICROPY_INCLUDED_ALIF_CYW43_CONFIGPORT_H
