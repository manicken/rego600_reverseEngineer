/**
 * text_display.h - draws the 20x4 shadow buffer (panel_proto) on the
 * KS0108 with the font generated from the simulator.
 */
#pragma once

#include <stdint.h>

void text_display_init(void);

/** redraw up to TEXT_CELLS_PER_PASS changed cells; call from the main loop */
void text_display_task(void);

/** draw one cell now (also used by the tests) */
void text_display_draw_cell(uint8_t row, uint8_t col, uint8_t ch, uint8_t charset);
