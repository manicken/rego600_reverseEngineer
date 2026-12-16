/**
 * hd44780.h - 20x4 HD44780 text LCD on the shared 8-bit bus, write only
 * (R/W to GND, so fixed delays instead of the busy flag).
 *
 * Standard 16-pin pinout:
 *  1 VSS   2 VDD   3 V0 (contrast)   4 RS   5 R/W   6 E
 *  7-14 DB0-DB7   15 A (LED+)   16 K (LED-)
 *
 * The REGO sends HD44780 character codes (ROM code A00: 0xDF degree,
 * 0xE1 a-umlaut, 0xEF o-umlaut, 0x7E/0x7F arrows), so they go out as is.
 * Chars 1..8 are CGRAM: code 8 shows slot 0, like on the original panel.
 */
#pragma once

#include <stdint.h>

#define HD44780_COLS 20
#define HD44780_ROWS 4

/** power-up init: 8-bit, 2-line mode (= 4 rows), cleared, CGRAM set 0, display on */
void hd44780_init(void);

/** load CGRAM with the normal (0) or bars (1) set; chars 1..8 on screen change with it */
void hd44780_load_cgram(uint8_t set);

/** write one char at row 0..3, col 0..19 */
void hd44780_put(uint8_t row, uint8_t col, uint8_t ch);
