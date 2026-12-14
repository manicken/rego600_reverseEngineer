/**
 * ks0108.h - 128x64 graphic LCD made of two KS0108 halves, write only.
 * Memory: 8 pages of 8 pixel rows; a data byte is one column of 8 pixels
 * (bit 0 at the top); the column address auto-increments after a write.
 */
#pragma once

#include <stdint.h>

#define KS0108_WIDTH 128
#define KS0108_PAGES 8

void ks0108_init(void); /* display on, start line 0, cleared */
void ks0108_clear(void);

/** set page + column on the half that owns column x */
void ks0108_goto(uint8_t page, uint8_t x);

/** write one column byte at x (x must follow the previous one, or call goto) */
void ks0108_data(uint8_t x, uint8_t value);
