/**
 * panel_io.h - buttons and LEDs, as pure logic (no hardware access).
 */
#pragma once

#include <stdint.h>

void panel_io_init(void);

/** feed one scan of the button latch (raw levels); handles wheel auto-repeat */
void panel_io_buttons(uint8_t raw, uint16_t now_ms);

/** LED latch value for this moment (byte 4 with blinking applied) */
uint8_t panel_io_leds(uint16_t now_ms);
