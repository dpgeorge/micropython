/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2025-2026 Damien P. George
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

#include "py/mperrno.h"
#include "py/mphal.h"

#if MICROPY_PY_NETWORK_CYW43

#include "lib/cyw43-driver/src/cyw43.h"

#if !CYW43_USE_SPI

#include "lib/cyw43-driver/src/cyw43_sdio.h"
#include "irq.h"
#include "pendsv.h"
#include "se_services.h"
#include "sd_host.h"
#include "sys_ctrl_sd.h"

// This driver polls for the end of each transfer and moves data through the controller's
// FIFO with the CPU.  DMA is not used because by default the SDMMC peripheral can't access
// DTCM, which is where the buffers are, and the caller must wait for the transfer anyway.

// The SD clock is 100MHz / divider.  This was measured: the additional division by 2
// that's described in the reference manual, and used by the DFP, does not exist.
#define SDIO_CLOCK_DIV_400KHZ (256)
#define SDIO_CLOCK_DIV_50MHZ (2)

#define SDIO_RESET_TIMEOUT_US (10000)
#define SDIO_CMD_TIMEOUT_US (10000)
#define SDIO_DATA_TIMEOUT_US (200000)

// Response type and checks to use for a command, for CMD_R.
#define SDIO_RESP_NONE (0x00)
#define SDIO_RESP_48 (0x02) // no CRC or index check, for R4
#define SDIO_RESP_48_CHECKED (0x1a) // for R1, R5 and R6
#define SDIO_CMD_DATA_PRESENT (0x20)

// Error bits in an R5 response that refer to the current command: general error,
// invalid function number and argument out of range.
#define SDIO_R5_ERRORS (0x0b00)

// Fields in the argument of CMD53.
#define SDIO_CMD53_ARG_FUNCTION(arg) (((arg) >> 28) & 7)
#define SDIO_CMD53_ARG_BLOCK_MODE (1U << 27)
#define SDIO_CMD53_ARG_WRITE (1U << 31)

// Argument for CMD52 to write to the I/O abort register of function 0.
#define SDIO_CMD52_ARG_ABORT(fn) (1U << 31 | 0x06 << 9 | (fn))

// All events except the card interrupt, which is enabled by cyw43_sdio_set_irq().
#define SDIO_NORMAL_INT_DEFAULT (SDHC_NORM_INTR_ALL_Msk & ~SDHC_INTR_CARD_Msk)

#if MICROPY_HW_CYW43_USE_WL_HOST_WAKE

// WL_HOST_WAKE is on P1_7.  This handler is excluded from machine_pin.c.
#define WL_HOST_WAKE_IRQN (GPIO1_IRQ7_IRQn)
#define WL_HOST_WAKE_IRQ_HANDLER GPIO1_IRQ7Handler

// Must run at IRQ priority above PendSV so it can wake cyw43-driver when PendSV is disabled.
// WL_HOST_WAKE is low-level triggered.  Mask the interrupt here while the event is processed,
// and unmask it in cyw43_post_poll_hook().
void WL_HOST_WAKE_IRQ_HANDLER(void) {
    if (gpio_read_int_rawstatus(pin_WL_HOST_WAKE->gpio, pin_WL_HOST_WAKE->pin)) {
        gpio_mask_interrupt(pin_WL_HOST_WAKE->gpio, pin_WL_HOST_WAKE->pin);
        gpio_interrupt_eoi(pin_WL_HOST_WAKE->gpio, pin_WL_HOST_WAKE->pin);
        pendsv_schedule_dispatch(PENDSV_DISPATCH_CYW43, cyw43_poll);
        __SEV();
    }
}

// Called by cyw43-driver at the end of every cyw43_poll (CYW43_POST_POLL_HOOK).
void cyw43_post_poll_hook(void) {
    if (cyw43_state.rx_deferred) {
        // Frames were left in the chip: keep the interrupt masked until they're read.
        cyw43_port_rx_deferred();
        return;
    }
    cyw43_wl_host_wake_irq_enable();
}

void cyw43_wl_host_wake_irq_enable(void) {
    gpio_interrupt_eoi(pin_WL_HOST_WAKE->gpio, pin_WL_HOST_WAKE->pin);
    gpio_unmask_interrupt(pin_WL_HOST_WAKE->gpio, pin_WL_HOST_WAKE->pin);
}
#else
// Called by cyw43-driver at the end of every cyw43_poll (CYW43_POST_POLL_HOOK).  cyw43-driver
// leaves the SDIO card interrupt disabled if it left frames in the chip.
void cyw43_post_poll_hook(void) {
    if (cyw43_state.rx_deferred) {
        cyw43_port_rx_deferred();
    }
}

#endif

static void sdio_pin_config_alt(mp_hal_pin_obj_t pin, uint32_t pull, uint16_t alt) {
    // Configure as an input first, so the state of the pin can be read as a GPIO.
    mp_hal_pin_config(pin, MP_HAL_PIN_MODE_INPUT, pull, 0, 0, 0, true);
    mp_hal_pin_config(pin, MP_HAL_PIN_MODE_ALT, pull, MP_HAL_PIN_SPEED_LOW, MP_HAL_PIN_DRIVE_4MA, alt, true);
}

static void sdio_pins_connect(void) {
    sdio_pin_config_alt(pin_WL_SDIO_CMD, MP_HAL_PIN_PULL_UP, MP_HAL_PIN_ALT(SD_CMD, -1));
    sdio_pin_config_alt(pin_WL_SDIO_D0, MP_HAL_PIN_PULL_UP, MP_HAL_PIN_ALT(SD_D0, -1));
    sdio_pin_config_alt(pin_WL_SDIO_D1, MP_HAL_PIN_PULL_UP, MP_HAL_PIN_ALT(SD_D1, -1));
    sdio_pin_config_alt(pin_WL_SDIO_D2, MP_HAL_PIN_PULL_UP, MP_HAL_PIN_ALT(SD_D2, -1));
    sdio_pin_config_alt(pin_WL_SDIO_D3, MP_HAL_PIN_PULL_UP, MP_HAL_PIN_ALT(SD_D3, -1));
    sdio_pin_config_alt(pin_WL_SDIO_CLK, MP_HAL_PIN_PULL_NONE, MP_HAL_PIN_ALT(SD_CLK, -1));
}

// The controller drives CMD and D0-D3 low when its bus power is off, and the WLAN chip
// doesn't start its SDIO interface if they are low when WL_REG_ON goes high.  So the pins
// must be disconnected from the controller whenever it's not in use.
static void sdio_pins_disconnect(void) {
    mp_hal_pin_config(pin_WL_SDIO_CMD, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);
    mp_hal_pin_config(pin_WL_SDIO_D0, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);
    mp_hal_pin_config(pin_WL_SDIO_D1, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);
    mp_hal_pin_config(pin_WL_SDIO_D2, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);
    mp_hal_pin_config(pin_WL_SDIO_D3, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);
    mp_hal_pin_low(pin_WL_SDIO_CLK);
    mp_hal_pin_output(pin_WL_SDIO_CLK);
}

static bool sdio_is_enabled(void) {
    return CLKCTL_PER_MST->PERIPH_CLK_ENA & PERIPH_CLK_ENA_SDC_CKEN;
}

static void sdio_reset(uint8_t mask) {
    SDMMC->SDMMC_SW_RST_R = mask;
    uint32_t start = mp_hal_ticks_us();
    while ((SDMMC->SDMMC_SW_RST_R & mask) && mp_hal_ticks_us() - start < SDIO_RESET_TIMEOUT_US) {
    }
}

static void sdio_start_internal_clock(uint32_t clk_ctrl) {
    SDMMC->SDMMC_CLK_CTRL_R = clk_ctrl | SDHC_INTERNAL_CLK_EN_Msk;
    uint32_t start = mp_hal_ticks_us();
    while (!(SDMMC->SDMMC_CLK_CTRL_R & SDHC_INTERNAL_CLK_STABLE_Msk)
           && mp_hal_ticks_us() - start < SDIO_RESET_TIMEOUT_US) {
    }
}

static void sdio_set_clock(uint32_t divider) {
    SDMMC->SDMMC_CLK_CTRL_R = 0;
    sdio_start_internal_clock((divider & 0xff) << SDHC_FREQ_SEL_Pos
        | (divider >> 8) << SDHC_UPPER_FREQ_SEL_Pos
        | SDHC_PLL_EN_Msk);
    SDMMC->SDMMC_CLK_CTRL_R |= SDHC_CLK_EN_Msk;
}

// Start the controller with a 1-bit bus at 400kHz, and connect it to the pins.
static void sdio_start(void) {
    enable_sd_periph_clk();

    // The internal clock must be running during the reset.  Otherwise the reset doesn't
    // clear the state left by an earlier command error, and the next data write stalls.
    sdio_start_internal_clock(0);
    sdio_reset(SDHC_SW_RST_ALL_Msk);

    // Turn on bus power.  This doesn't control the voltage of the signals.
    SDMMC->SDMMC_PWR_CTRL_R = SDHC_PC_BUS_VSEL_3V3_Msk | SDHC_PC_BUS_PWR_VDD1_Msk;
    SDMMC->SDMMC_TOUT_CTRL_R = 0x0e; // maximum data timeout

    // Latch all events so they can be polled, but don't generate any interrupts.
    SDMMC->SDMMC_NORMAL_INT_SIGNAL_EN_R = 0;
    SDMMC->SDMMC_ERROR_INT_SIGNAL_EN_R = 0;
    SDMMC->SDMMC_NORMAL_INT_STAT_EN_R = SDIO_NORMAL_INT_DEFAULT;
    SDMMC->SDMMC_ERROR_INT_STAT_EN_R = SDHC_ERROR_INTR_ALL_Msk;

    SDMMC->SDMMC_HOST_CTRL1_R = 0;
    sdio_set_clock(SDIO_CLOCK_DIV_400KHZ);
    sdio_pins_connect();

    // The card needs at least 74 clock cycles before the first command.
    mp_hal_delay_us(250);

    NVIC_ClearPendingIRQ(SDMMC_IRQ_IRQn);
    NVIC_SetPriority(SDMMC_IRQ_IRQn, IRQ_PRI_CYW43);
    NVIC_EnableIRQ(SDMMC_IRQ_IRQn);
}

void cyw43_sdio_init(void) {
    // Enable the controller's base clock, and the clock for its timeout counter.
    se_services_enable_clock(CLKEN_CLK_100M, true);
    se_services_enable_clock(CLKEN_CLK_20M, true);

    sdio_start();

    #if MICROPY_HW_CYW43_USE_WL_HOST_WAKE
    // Enable a pull-up on WL_HOST_WAKE.  If the pin isn't connected it could otherwise float
    // low, and then its interrupt would continuously schedule cyw43_poll.
    mp_hal_pin_config(pin_WL_HOST_WAKE, MP_HAL_PIN_MODE_INPUT, MP_HAL_PIN_PULL_UP, 0, 0, 0, true);

    // Configure IRQ for WL_HOST_WAKE.  It stays enabled when the bus is stopped by
    // cyw43_sdio_deinit(), so that the WLAN chip can wake the host.
    NVIC_SetPriority(WL_HOST_WAKE_IRQN, IRQ_PRI_CYW43);
    NVIC_ClearPendingIRQ(WL_HOST_WAKE_IRQN);
    NVIC_EnableIRQ(WL_HOST_WAKE_IRQN);
    #endif
}

void cyw43_sdio_reinit(void) {
    if (!sdio_is_enabled()) {
        sdio_start();
        cyw43_sdio_enable_high_speed_4bit();
    }
}

void cyw43_sdio_deinit(void) {
    if (sdio_is_enabled()) {
        cyw43_sdio_set_irq(false);
        NVIC_DisableIRQ(SDMMC_IRQ_IRQn);
        sdio_pins_disconnect();
        SDMMC->SDMMC_CLK_CTRL_R = 0;
        SDMMC->SDMMC_PWR_CTRL_R = 0;
        disable_sd_periph_clk();
    }
}

// This is only called by cyw43-driver if WL_HOST_WAKE isn't used.
void cyw43_sdio_set_irq(bool enable) {
    // The card interrupt is level triggered, and can only be cleared by disabling its status.
    if (enable) {
        SDMMC->SDMMC_NORMAL_INT_STAT_EN_R = SDIO_NORMAL_INT_DEFAULT | SDHC_INTR_CARD_Msk;
        SDMMC->SDMMC_NORMAL_INT_SIGNAL_EN_R = SDHC_INTR_CARD_Msk;
    } else {
        SDMMC->SDMMC_NORMAL_INT_SIGNAL_EN_R = 0;
        SDMMC->SDMMC_NORMAL_INT_STAT_EN_R = SDIO_NORMAL_INT_DEFAULT;
    }
}

void SDMMC_IRQHandler(void) {
    // Disable the interrupt until the event is processed: cyw43_poll will re-enable it.
    cyw43_sdio_set_irq(false);
    __DSB();
    if (cyw43_poll) {
        pendsv_schedule_dispatch(PENDSV_DISPATCH_CYW43, cyw43_poll);
    }
    __SEV();
}

void cyw43_sdio_enable_high_speed_4bit(void) {
    SDMMC->SDMMC_HOST_CTRL1_R = SDMMC_4_BIT_WIDTH_Msk | SDHC_HOST_CTRL1_HIGH_SPEED_MODE_EN;
    sdio_set_clock(SDIO_CLOCK_DIV_50MHZ);
}

// Reading the time with mp_hal_ticks_us() is slow on this MCU: it reads the UTIMER with
// interrupts disabled and does a 64-bit division, about 0.5us in all.  That's much slower than
// polling a controller register, and the events waited for here usually arrive within a few
// microseconds.  So these loops only read the time once every SDIO_POLLS_PER_TIME_CHECK polls.
#define SDIO_POLLS_PER_TIME_CHECK (64)

typedef struct _sdio_timeout_t {
    uint32_t polls;
    uint32_t start_us;
} sdio_timeout_t;

// Call once per poll.  The timeout is measured from the first time check, so it starts after
// SDIO_POLLS_PER_TIME_CHECK polls, which is a few microseconds late.
static inline bool sdio_timeout_expired(sdio_timeout_t *t, uint32_t timeout_us) {
    if (++t->polls % SDIO_POLLS_PER_TIME_CHECK != 0) {
        return false;
    }
    uint32_t now = mp_hal_ticks_us();
    if (t->polls == SDIO_POLLS_PER_TIME_CHECK) {
        t->start_us = now;
        return false;
    }
    return now - t->start_us >= timeout_us;
}

// Wait for the given event and then clear it.
static int sdio_wait_event(uint32_t event, uint32_t timeout_us) {
    sdio_timeout_t timeout = { 0 };
    for (;;) {
        uint32_t status = SDMMC->SDMMC_NORMAL_INT_STAT_R;
        if (status & SDHC_INTR_ERR_Msk) {
            uint32_t error = SDMMC->SDMMC_ERROR_INT_STAT_R;
            return error & (SDHC_INTR_ERR_CT_Msk | SDHC_INTR_ERR_DT_Msk) ? -MP_ETIMEDOUT : -MP_EIO;
        }
        if (status & event) {
            SDMMC->SDMMC_NORMAL_INT_STAT_R = event;
            return 0;
        }
        if (sdio_timeout_expired(&timeout, timeout_us)) {
            return -MP_ETIMEDOUT;
        }
    }
}

// Send a command and wait for its response.
static int sdio_command(uint32_t cmd, uint32_t arg, uint32_t flags, uint32_t *resp) {
    uint32_t inhibit = SDHC_CMD_INHIBIT_Msk;
    if (flags & SDIO_CMD_DATA_PRESENT) {
        inhibit |= SDHC_DAT_INHIBIT_Msk;
    }
    sdio_timeout_t timeout = { 0 };
    while (SDMMC->SDMMC_PSTATE_REG & inhibit) {
        if (sdio_timeout_expired(&timeout, SDIO_CMD_TIMEOUT_US)) {
            return -MP_ETIMEDOUT;
        }
    }

    // Clear all events and send the command.
    SDMMC->SDMMC_NORMAL_INT_STAT_R = SDHC_NORM_INTR_ALL_Msk;
    SDMMC->SDMMC_ERROR_INT_STAT_R = SDHC_ERROR_INTR_ALL_Msk;
    SDMMC->SDMMC_ARGUMENT_R = arg;
    SDMMC->SDMMC_CMD_R = cmd << SDHC_CMD_IDX_Pos | flags;

    int ret = sdio_wait_event(SDHC_INTR_CC_Msk, SDIO_CMD_TIMEOUT_US);
    if (ret == 0) {
        *resp = SDMMC->SDMMC_RESP01_R;
    }
    return ret;
}

// This must be called after any error.  Otherwise the next data write stalls.
static void sdio_clear_error(void) {
    sdio_reset(SDHC_SW_RST_CMD_Msk | SDHC_SW_RST_DAT_Msk);
}

int cyw43_sdio_transfer(uint32_t cmd, uint32_t arg, uint32_t *resp) {
    uint32_t flags = SDIO_RESP_48_CHECKED;
    if (cmd == 0) {
        flags = SDIO_RESP_NONE;
    } else if (cmd == 5) {
        flags = SDIO_RESP_48;
    }

    SDMMC->SDMMC_XFER_MODE_R = 0;
    uint32_t r;
    int ret = sdio_command(cmd, arg, flags, &r);
    if (ret != 0) {
        sdio_clear_error();
        return ret;
    }
    if (cmd == 52 && (r & SDIO_R5_ERRORS)) {
        return -MP_EIO;
    }
    if (resp != NULL) {
        *resp = r;
    }
    return 0;
}

static int sdio_transfer_data(bool write, uint32_t block_size, size_t len, uint8_t *buf) {
    uint32_t ready = write ? SDHC_INTR_BWR_Msk : SDHC_INTR_BRR_Msk;
    while (len) {
        // The controller signals once for each block that it's ready to transfer.
        int ret = sdio_wait_event(ready, SDIO_DATA_TIMEOUT_US);
        if (ret != 0) {
            return ret;
        }

        // The buffer may be unaligned.  The compiler generates single word accesses here.
        uint8_t *top = buf + (block_size & ~3);
        if (write) {
            for (; buf < top; buf += 4) {
                SDMMC->SDMMC_BUF_DATA_R = __UNALIGNED_UINT32_READ(buf);
            }
        } else {
            for (; buf < top; buf += 4) {
                __UNALIGNED_UINT32_WRITE(buf, SDMMC->SDMMC_BUF_DATA_R);
            }
        }

        // Transfer the remainder, if the size isn't a multiple of 4.
        size_t rem = block_size & 3;
        if (rem) {
            uint32_t word = 0;
            if (write) {
                memcpy(&word, buf, rem);
                SDMMC->SDMMC_BUF_DATA_R = word;
            } else {
                word = SDMMC->SDMMC_BUF_DATA_R;
                memcpy(buf, &word, rem);
            }
            buf += rem;
        }

        len -= block_size;
    }

    return sdio_wait_event(SDHC_INTR_TC_Msk, SDIO_DATA_TIMEOUT_US);
}

int cyw43_sdio_transfer_cmd53(uint32_t block_size, uint32_t arg, size_t len, uint8_t *buf) {
    bool write = arg & SDIO_CMD53_ARG_WRITE;
    if (!(arg & SDIO_CMD53_ARG_BLOCK_MODE)) {
        // Byte mode transfers all the data as a single block.
        block_size = len;
    }
    if (block_size == 0 || len == 0 || len % block_size != 0) {
        return -MP_EINVAL;
    }

    uint32_t xfer_mode = write ? SDHC_XFER_MODE_DATA_XFER_WR_Msk : SDHC_XFER_MODE_DATA_XFER_RD_Msk;
    if (arg & SDIO_CMD53_ARG_BLOCK_MODE) {
        xfer_mode |= SDHC_XFER_MODE_MULTI_BLK_SEL_Msk | SDHC_XFER_MODE_BLK_CNT_Msk;
    }
    SDMMC->SDMMC_BLOCKSIZE_R = block_size;
    SDMMC->SDMMC_BLOCKCOUNT_R = len / block_size;
    SDMMC->SDMMC_XFER_MODE_R = xfer_mode;

    uint32_t resp;
    int ret = sdio_command(53, arg, SDIO_RESP_48_CHECKED | SDIO_CMD_DATA_PRESENT, &resp);
    if (ret == 0) {
        if (resp & SDIO_R5_ERRORS) {
            ret = -MP_EIO;
        } else {
            ret = sdio_transfer_data(write, block_size, len, buf);
        }
    }

    if (ret != 0) {
        // Reset the controller, and stop the card if it's still transferring data.
        sdio_clear_error();
        cyw43_sdio_transfer(52, SDIO_CMD52_ARG_ABORT(SDIO_CMD53_ARG_FUNCTION(arg)), NULL);
    }

    return ret;
}

#endif // !CYW43_USE_SPI

#if CYW43_ENABLE_SAE_HOST

#include <string.h>
#include "py/runtime.h"
#include "irq.h"
#include "se_services.h"

// The SAE work needs a few hundred milliseconds and allocates memory through mbedTLS, so it runs
// from the scheduler, not from cyw43_poll (which runs at PendSV level).
static mp_sched_node_t cyw43_sae_sched_node;

static void cyw43_sae_sched_callback(mp_sched_node_t *node) {
    if (__get_IPSR() != 0 || __get_BASEPRI() != 0) {
        // Scheduled callbacks can run while the driver is part-way through something: from
        // cyw43_delay_ms with the driver lock held, or from cyw43_poll at PendSV level when
        // printing waits for USB.  Try again later, from plain thread context; the scheduler won't
        // run this node again in the current pass.
        mp_sched_schedule_node(node, cyw43_sae_sched_callback);
        return;
    }
    cyw43_wifi_sae_process(&cyw43_state);
}

void cyw43_port_sae_schedule_work(void) {
    mp_sched_schedule_node(&cyw43_sae_sched_node, cyw43_sae_sched_callback);
}

// The SAE timer is checked by the network tick, every LWIP_TICK_RATE_MS.
static volatile bool cyw43_sae_timer_pending;
static volatile uint32_t cyw43_sae_timer_expiry_ms;

void cyw43_port_sae_schedule_work_after_ms(uint32_t ms) {
    cyw43_sae_timer_expiry_ms = mp_hal_ticks_ms() + ms;
    cyw43_sae_timer_pending = true;
}

// Called at PendSV level by the network tick.
void cyw43_port_sae_timer_tick(void) {
    if (cyw43_sae_timer_pending && (int32_t)(mp_hal_ticks_ms() - cyw43_sae_timer_expiry_ms) >= 0) {
        cyw43_sae_timer_pending = false;
        cyw43_port_sae_schedule_work();
    }
}

int cyw43_hal_random(void *ctx, unsigned char *buf, size_t len) {
    (void)ctx;
    while (len > 0) {
        uint64_t rnd = se_services_rand64();
        if (rnd == 0) {
            // se_services_rand64 returns 0 when the secure enclave can't give a random number.
            return -1;
        }
        size_t n = len < sizeof(rnd) ? len : sizeof(rnd);
        memcpy(buf, &rnd, n);
        buf += n;
        len -= n;
    }
    return 0;
}

#endif // CYW43_ENABLE_SAE_HOST

#endif // MICROPY_PY_NETWORK_CYW43
