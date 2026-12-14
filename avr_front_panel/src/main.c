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

#include "hal.h"
#include "panel_io.h"
#include "panel_proto.h"
#include "text_display.h"

void twi_slave_init(uint8_t address7);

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

    proto_put_string(0, 3, "REGO600 panel");
    proto_put_string(2, 1, "waiting for I2C on");
    proto_put_string(3, 6, "addr 0x08");

    uint8_t leds = panel_io_leds(0);
    hal_leds_write(leds);

    twi_slave_init(PANEL_I2C_ADDR);
    sei();

#if USE_WATCHDOG
    wdt_enable(WDTO_250MS);
#endif

    uint16_t last_scan = hal_millis();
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

        text_display_task();
    }
}

#endif /* __AVR__ */
