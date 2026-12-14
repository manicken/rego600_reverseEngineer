#include "i2c_bitbang.h"

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/time.h"

// ---- open-drain emulation ----------------------------------------------
// The output latch is 0 permanently; "low" = output enabled, "release" =
// input (the pull-ups take the line high).

static inline void sda_low(const bb_i2c_t *b) { gpio_set_dir(b->sda, GPIO_OUT); }
static inline void sda_release(const bb_i2c_t *b) { gpio_set_dir(b->sda, GPIO_IN); }
static inline void scl_low(const bb_i2c_t *b) { gpio_set_dir(b->scl, GPIO_OUT); }
static inline void scl_release(const bb_i2c_t *b) { gpio_set_dir(b->scl, GPIO_IN); }
static inline bool sda_read(const bb_i2c_t *b) { return gpio_get(b->sda); }
static inline bool scl_read(const bb_i2c_t *b) { return gpio_get(b->scl); }

static inline void half(const bb_i2c_t *b) { busy_wait_at_least_cycles(b->half_cycles); }

/** release SCL and wait until it really is high (clock stretching) */
static bool scl_release_wait(const bb_i2c_t *b) {
    scl_release(b);
    if (scl_read(b)) return true;

    const uint32_t t0 = time_us_32();
    uint32_t polls = 0;
    while (!scl_read(b)) {
        if ((time_us_32() - t0) > b->stretch_timeout_us) return false;
        // keep USB alive during long stretches, but not on every poll
        if (b->idle_hook && (++polls & 0xFF) == 0) b->idle_hook();
    }
    return true;
}

void bb_init(bb_i2c_t *b, unsigned sda, unsigned scl, uint32_t freq_hz,
             uint32_t stretch_timeout_us, bool internal_pullups) {
    b->sda = sda;
    b->scl = scl;
    b->half_cycles = clock_get_hz(clk_sys) / (2u * freq_hz);
    b->stretch_timeout_us = stretch_timeout_us;
    b->idle_hook = 0;

    const unsigned pins[2] = {sda, scl};
    for (int i = 0; i < 2; i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_put(pins[i], 0);
        if (internal_pullups) gpio_pull_up(pins[i]);
        else gpio_disable_pulls(pins[i]);
        gpio_set_input_hysteresis_enabled(pins[i], true);
        gpio_set_slew_rate(pins[i], GPIO_SLEW_RATE_SLOW);
    }
}

bool bb_bus_idle(const bb_i2c_t *b) {
    return sda_read(b) && scl_read(b);
}

bb_status_t bb_start(bb_i2c_t *b, bool repeated) {
    if (repeated) {
        // SCL is low (we hold it): SDA up, SCL up, then the START edge
        sda_release(b);
        half(b);
        if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
        half(b);
        if (!sda_read(b)) return BB_BUS_ERROR; // someone holds SDA
    } else {
        if (!bb_bus_idle(b)) return BB_BUS_ERROR;
        half(b);
    }
    sda_low(b); // START: SDA falls while SCL is high
    half(b);
    scl_low(b);
    half(b);
    return BB_OK;
}

bb_status_t bb_write_byte(bb_i2c_t *b, uint8_t byte) {
    for (int i = 7; i >= 0; i--) {
        const bool bit = (byte >> i) & 1;
        if (bit) sda_release(b); else sda_low(b);
        half(b);
        if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
        // we sent a 1 but the line is low: someone else drives SDA
        if (bit && !sda_read(b)) {
            scl_low(b);
            sda_release(b);
            return BB_BUS_ERROR;
        }
        half(b);
        scl_low(b);
    }

    // ACK bit: the slave pulls SDA low
    sda_release(b);
    half(b);
    if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
    const bool nack = sda_read(b);
    half(b);
    scl_low(b);
    return nack ? BB_NACK : BB_OK;
}

bb_status_t bb_read_byte(bb_i2c_t *b, uint8_t *out, bool ack) {
    uint8_t v = 0;
    sda_release(b);
    for (int i = 0; i < 8; i++) {
        half(b);
        if (!scl_release_wait(b)) { *out = 0xFF; return BB_STRETCH_TIMEOUT; }
        v = (uint8_t)((v << 1) | (sda_read(b) ? 1 : 0));
        half(b);
        scl_low(b);
    }
    *out = v;

    // our ACK / NACK
    if (ack) sda_low(b); else sda_release(b);
    half(b);
    if (!scl_release_wait(b)) { sda_release(b); return BB_STRETCH_TIMEOUT; }
    half(b);
    scl_low(b);
    sda_release(b);
    return BB_OK;
}

bb_status_t bb_stop(bb_i2c_t *b) {
    // SCL is low: SDA low, SCL up, then SDA rises = STOP
    sda_low(b);
    half(b);
    if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
    half(b);
    sda_release(b);
    half(b);
    if (!sda_read(b)) {
        // a slave is still driving SDA (e.g. the first bit of a read that
        // the master never clocked out) - clock it free
        return bb_recover(b);
    }
    return BB_OK;
}

bb_status_t bb_recover(bb_i2c_t *b) {
    sda_release(b);
    if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
    half(b);

    // clock until the slave lets go of SDA (it is in the middle of sending)
    for (int i = 0; i < 9 && !sda_read(b); i++) {
        scl_low(b);
        half(b);
        if (!scl_release_wait(b)) return BB_STRETCH_TIMEOUT;
        half(b);
    }
    if (!sda_read(b)) return BB_BUS_ERROR;

    // START + STOP with SCL kept high the whole time: resets every slave's
    // state machine, and no slave gets another clock to drive a bit with
    sda_low(b);
    half(b);
    sda_release(b);
    half(b);
    return bb_bus_idle(b) ? BB_OK : BB_BUS_ERROR;
}
