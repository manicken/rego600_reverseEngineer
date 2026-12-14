/**
 * pico_i2c_bridge - raw USB <-> I2C bridge for the REGO600 / 80C552 simulator.
 *
 * USB CDC (TinyUSB, no stdio) carries SLIP frames of the protocol in
 * protocol.h; bus A is driven as I2C master by the bit-bang layer.
 *
 * Main loop: service USB, decode incoming bytes, execute each frame
 * synchronously (in order), send the reply. One byte on the bus takes
 * ~90 us at 100 kHz; USB is serviced from the clock-stretch wait as well.
 */
#include "bsp/board_api.h"
#include "hardware/gpio.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "bridge.h"
#include "config.h"
#include "slip.h"

static bb_i2c_t bus_a;
static slip_decoder_t rx_slip;
static bool host_connected = false;
static uint32_t led_off_at_ms = 0;

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void led_set(bool on) {
#ifdef ACTIVITY_LED_PIN
    gpio_put(ACTIVITY_LED_PIN, on);
#else
    (void)on;
#endif
}

static void led_activity(void) {
    led_set(true);
    led_off_at_ms = now_ms() + ACTIVITY_LED_MS;
}

/** write all bytes to the CDC, servicing USB while the FIFO is full */
static void cdc_write_all(const uint8_t *data, size_t len) {
    const uint32_t t0 = now_ms();
    while (len) {
        if (!tud_ready()) return; // not enumerated: drop
        const uint32_t n = tud_cdc_write(data, (uint32_t)len);
        data += n;
        len -= n;
        if (len) {
            tud_cdc_write_flush();
            tud_task();
            if (now_ms() - t0 > 100) return; // host not reading: drop the rest
        }
    }
}

static void tx_frame(const uint8_t *frame, size_t len) {
    static uint8_t enc[2 * BRIDGE_MAX_REPLY + 2];
    if (len > BRIDGE_MAX_REPLY) len = BRIDGE_MAX_REPLY;
    cdc_write_all(enc, slip_encode(frame, len, enc));
    tud_cdc_write_flush();
}

/** keeps USB alive while a slave stretches the clock */
static void usb_idle_hook(void) {
    tud_task();
}

static void usb_rx_task(void) {
    uint8_t buf[64];
    while (tud_cdc_available()) {
        const uint32_t n = tud_cdc_read(buf, sizeof(buf));
        for (uint32_t i = 0; i < n; i++) {
            if (slip_decoder_push(&rx_slip, buf[i])) {
                led_activity();
                bridge_handle_frame(rx_slip.buf, rx_slip.len, now_ms());
            }
        }
    }
}

// The host opens/closes the port: DTR follows (WebSerial: setSignals).
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
    (void)itf;
    (void)rts;
    if (host_connected && !dtr) bridge_host_gone();
    host_connected = dtr;
    slip_decoder_reset(&rx_slip);
}

// "1200 baud touch" -> reboot into BOOTSEL, so the firmware can be updated
// without pressing the button (same convention as Arduino / pico-sdk stdio).
void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *coding) {
    (void)itf;
    if (coding->bit_rate == 1200) reset_usb_boot(0, 0);
}

int main(void) {
    board_init();

#ifdef ACTIVITY_LED_PIN
    gpio_init(ACTIVITY_LED_PIN);
    gpio_set_dir(ACTIVITY_LED_PIN, GPIO_OUT);
#endif
    led_set(true); // on until USB is up

    // bus B (future MITM slave side): keep it high-impedance
    gpio_init(BUS_B_SDA_PIN);
    gpio_init(BUS_B_SCL_PIN);
    gpio_set_dir(BUS_B_SDA_PIN, GPIO_IN);
    gpio_set_dir(BUS_B_SCL_PIN, GPIO_IN);
    gpio_disable_pulls(BUS_B_SDA_PIN);
    gpio_disable_pulls(BUS_B_SCL_PIN);

    bb_init(&bus_a, BUS_A_SDA_PIN, BUS_A_SCL_PIN, BUS_A_FREQ_HZ, STRETCH_TIMEOUT_US, BUS_INTERNAL_PULLUPS);
    bus_a.idle_hook = usb_idle_hook;
    slip_decoder_reset(&rx_slip);

    tud_init(BOARD_TUD_RHPORT);
    bridge_init(&bus_a, tx_frame, BRIDGE_NAME);
    led_set(false);

    while (true) {
        tud_task();
        usb_rx_task();
        bridge_poll(now_ms());
        if (led_off_at_ms && (int32_t)(now_ms() - led_off_at_ms) >= 0) {
            led_set(false);
            led_off_at_ms = 0;
        }
    }
}
