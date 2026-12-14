/**
 * hal.h - hardware access. hal_avr.c implements it for the ATmega328P;
 * the host tests provide their own (with a simulated KS0108).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void hal_init(void);

/** one write to a KS0108 half: chip 0 = left (x 0..63), 1 = right; di 0 = command, 1 = data */
void hal_lcd_write(uint8_t chip, uint8_t di, uint8_t value);

/** read the button latch (raw levels of its 8 inputs) */
uint8_t hal_buttons_read(void);

/** load the LED latch */
void hal_leds_write(uint8_t value);

/** mode switch closed (direct link)? read it once at power-up */
bool hal_direct_link_selected(void);

/** milliseconds since start (wraps) */
uint16_t hal_millis(void);
