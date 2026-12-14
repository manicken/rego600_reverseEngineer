/**
 * panel_proto.h - the REGO600 front panel I2C protocol (slave side).
 *
 * Master write, one character per transaction (5 bytes):
 *   [row 1..4] [col 1..20] [char] [byte4: LEDs, backlight, charset] [byte5: blink]
 *   byte4: 0x02 pump 0x04 power 0x08 warm water 0x10 alarm 0x20 add heat
 *          0x40 backlight 0x80 alternative charset (bars) for chars 1..8
 *   byte5: the same bit positions = blink
 *
 * Master read (2 bytes):
 *   A: buttons pressed since the last read (latched) | 0x01 = wheel event
 *   B: buttons held now                              | 0x01 wheel, 0x80 = wheel left
 *   Button bits: 0x04 right 0x08 middle 0x10 left 0x20 power.
 *   Read rules (as in 80c552-sim/panels/panel_front_panel.js):
 *   - wheel event: A = 0x01, B = 0x01 (right) / 0x81 (left), consumed by the read
 *   - otherwise A is cleared after the read once it no longer equals the held
 *     buttons, i.e. a press is reported at least once, and as long as held
 *
 * The ISR side (proto_rx_* / proto_tx_*) only touches RAM; the main loop
 * draws the shadow buffer and drives LEDs from it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* ---- shared state (written by the ISR, read by the main loop) ---- */
extern volatile uint8_t proto_chars[TEXT_ROWS][TEXT_COLS];
extern volatile uint8_t proto_dirty[TEXT_ROWS][TEXT_COLS];
extern volatile uint8_t proto_byte4; /* LEDs, backlight, charset */
extern volatile uint8_t proto_byte5; /* blink */
extern volatile bool proto_got_data; /* a master has written at least once */

void proto_init(void);

/* ---- ISR side ---- */
void proto_rx_start(void);       /* SLA+W */
void proto_rx_byte(uint8_t b);   /* data byte from the master */
uint8_t proto_tx_start(void);    /* SLA+R: returns byte A */
uint8_t proto_tx_next(void);     /* following bytes */

/* ---- main-loop side (interrupt safe) ---- */
void proto_set_buttons(uint8_t held);   /* BTN_PANEL_MASK bits currently held */
void proto_wheel_step(int8_t dir);      /* +1 right, -1 left */

/* put text directly into the shadow buffer (splash screen) */
void proto_put_string(uint8_t row, uint8_t col, const char *s);
void proto_clear(void);
