/**
 * avr_front_panel - a home-made REGO600 front panel.
 *
 * ATmega328P (Arduino Nano) as I2C slave 0x08, speaking the same protocol
 * as the original PIC panel: 20x4 text shown on a 128x64 KS0108, five
 * LEDs + backlight and six TP223 touch buttons through two 74HC573
 * latches on the display's data bus. Works against the simulator (through
 * pico_i2c_bridge) and, being 5 V, electrically against the real REGO bus.
 *
 * Bare metal (no Arduino core), flashed through the normal bootloader.
 */
#ifdef __AVR__

#include "config.h"

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/wdt.h>

#include "bridge_link.h"
#include "hal.h"
#include "panel_io.h"
#include "panel_proto.h"
#include "slip.h"
#include "text_display.h"
#include "uart.h"

void twi_slave_init(uint8_t address7);

static slip_decoder_t link_slip;
static uint16_t link_frames_rx, link_frames_tx;

static void link_tx(const uint8_t *frame, size_t len) {
    uint8_t enc[2 * 40 + 2];
    if (len > 40) len = 40;
    uart_write(enc, slip_encode(frame, len, enc));
    link_frames_tx++;
}

/* writes v right-aligned in w digits */
static void put_u16(char *p, uint8_t w, uint16_t v) {
    while (w--) {
        p[w] = (char)('0' + v % 10);
        v /= 10;
        if (!v) break;
    }
}

/** direct link diagnostics on row 1 while the splash is shown:
    rx = bytes received, e = bytes with framing errors (baud/clock wrong),
    f = SLIP frames received, t = frames sent back */
static void link_diag(void) {
    uint16_t bytes, errors;
    uart_stats(&bytes, &errors);
    char s[] = "r   0 e  0 f  0 t  0"; /* 20 chars; counters only grow */
    put_u16(&s[1], 4, bytes);
    put_u16(&s[7], 3, errors);
    put_u16(&s[12], 3, link_frames_rx);
    put_u16(&s[17], 3, link_frames_tx);
    proto_put_string(1, 0, s);
}

/** direct link: feed received bytes into the bridge protocol */
static void link_task(void) {
    int16_t c;
    /* a bounded number per pass, so drawing and buttons keep running */
    for (uint8_t i = 0; i < 64 && (c = uart_getc()) >= 0; i++) {
        if (slip_decoder_push(&link_slip, (uint8_t)c)) {
            link_frames_rx++;
            bridge_link_handle_frame(link_slip.buf, link_slip.len);
        }
    }
}

/* the watchdog stays on across a reset - switch it off as early as possible */
void wdt_early_off(void) __attribute__((naked, used, section(".init3")));
void wdt_early_off(void) {
    MCUSR = 0;
    wdt_disable();
}

int main(void) {
    hal_init();
    proto_init();
    panel_io_init();
    text_display_init();

    const bool direct = hal_direct_link_selected();

    proto_put_string(0, 3, "REGO600 panel");
    if (direct) {
        proto_put_string(2, 2, "direct link mode");
        proto_put_string(3, 1, "serial 115200 8N1");
    } else {
        proto_put_string(2, 1, "waiting for I2C on");
        proto_put_string(3, 6, "addr 0x08");
    }

    uint8_t leds = panel_io_leds(0);
    hal_leds_write(leds);

    if (direct) {
        slip_decoder_reset(&link_slip);
        bridge_link_init(link_tx);
        uart_init(DIRECT_LINK_BAUD);
    } else {
        twi_slave_init(PANEL_I2C_ADDR);
    }
    sei();

#if USE_WATCHDOG
    wdt_enable(WDTO_250MS);
#endif

    uint16_t last_scan = hal_millis();
    uint16_t last_diag = last_scan;
    for (;;) {
#if USE_WATCHDOG
        wdt_reset();
#endif
        const uint16_t now = hal_millis();

        if ((uint16_t)(now - last_scan) >= BUTTON_SCAN_MS) {
            last_scan = now;
            panel_io_buttons(hal_buttons_read(), now);
        }

        const uint8_t l = panel_io_leds(now);
        if (l != leds) {
            leds = l;
            hal_leds_write(leds);
        }

        if (direct) {
            link_task();
            /* until the first panel write replaces the splash */
            if (!proto_got_data && (uint16_t)(now - last_diag) >= 200) {
                last_diag = now;
                link_diag();
            }
        }
        text_display_task();
    }
}

#endif /* __AVR__ */
