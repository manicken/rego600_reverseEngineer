#include "text_display.h"

#include "config.h"
#include "panel_proto.h"

static uint8_t drawn_charset;
static uint8_t next_row, next_col; /* round-robin scan position */

#if DISPLAY_HD44780
/* ---------------- HD44780: the controller has the font ---------------- */
#include "hd44780.h"

void text_display_draw_cell(uint8_t row, uint8_t col, uint8_t ch, uint8_t charset) {
    (void)charset; /* chars 1..8 follow whatever set is in CGRAM */
    hd44780_put(row, col, ch);
}

static void display_init(void) { hd44780_init(); }

/* new CGRAM contents change every char 1..8 on screen, no redraw needed */
static void charset_changed(uint8_t charset) { hd44780_load_cgram(charset); }

#else
/* ---------------- KS0108: draw the glyphs ourselves ---------------- */
#include "font.h"
#include "ks0108.h"
#include "port.h"

#define CELL_W 6 /* 5 px glyph + 1 px gap */

#if TEXT_DOUBLE_HEIGHT
#define PAGES_PER_ROW 2
#define ROW_PAGE(r) ((uint8_t)((r) * 2))
#else
#define PAGES_PER_ROW 1
#define ROW_PAGE(r) ((uint8_t)((r) * 2 + 1))
#endif

#if TEXT_DOUBLE_HEIGHT
/* 4 bits -> 8 bits, every bit doubled (abcd -> aabbccdd) */
static const uint8_t dbl[16] PROGMEM = {
    0x00, 0x03, 0x0C, 0x0F, 0x30, 0x33, 0x3C, 0x3F,
    0xC0, 0xC3, 0xCC, 0xCF, 0xF0, 0xF3, 0xFC, 0xFF,
};
#endif

static const uint8_t *glyph(uint8_t ch, uint8_t charset) {
    if (ch >= 1 && ch <= 8) return font_cgram[charset ? 1 : 0][ch - 1];
    return font_rom[ch];
}

void text_display_draw_cell(uint8_t row, uint8_t col, uint8_t ch, uint8_t charset) {
    const uint8_t *g = glyph(ch, charset);
    uint8_t cols[CELL_W];
    for (uint8_t i = 0; i < FONT_W; i++) cols[i] = PGM_BYTE(&g[i]);
    cols[FONT_W] = 0;

    const uint8_t x0 = (uint8_t)(TEXT_X0 + col * CELL_W);
    for (uint8_t p = 0; p < PAGES_PER_ROW; p++) {
        ks0108_goto((uint8_t)(ROW_PAGE(row) + p), x0);
        for (uint8_t i = 0; i < CELL_W; i++) {
            const uint8_t x = (uint8_t)(x0 + i);
            /* crossing into the other KS0108 half (with TEXT_X0 = 4 the halves
               meet exactly between cells 9 and 10; other offsets split a cell) */
            if (i && (x & 63) == 0) ks0108_goto((uint8_t)(ROW_PAGE(row) + p), x);
#if TEXT_DOUBLE_HEIGHT
            const uint8_t v = PGM_BYTE(&dbl[p ? (cols[i] >> 4) : (cols[i] & 0x0F)]);
#else
            const uint8_t v = cols[i];
#endif
            ks0108_data(x, v);
        }
    }
}

static void display_init(void) { ks0108_init(); }

/* switching the charset changes every char 1..8 already on screen,
   like a real HD44780 when its CGRAM is rewritten */
static void charset_changed(uint8_t charset) {
    (void)charset;
    for (uint8_t r = 0; r < TEXT_ROWS; r++)
        for (uint8_t c = 0; c < TEXT_COLS; c++)
            if (proto_chars[r][c] <= 8) proto_dirty[r][c] = 1;
}
#endif

void text_display_init(void) {
    display_init();
    drawn_charset = 0;
    next_row = next_col = 0;
}

void text_display_task(void) {
    const uint8_t charset = (proto_byte4 & 0x80) ? 1 : 0;
    if (charset != drawn_charset) {
        drawn_charset = charset;
        charset_changed(charset);
    }

    uint8_t drawn = 0;
    for (uint8_t n = 0; n < TEXT_ROWS * TEXT_COLS && drawn < TEXT_CELLS_PER_PASS; n++) {
        const uint8_t r = next_row, c = next_col;
        if (++next_col == TEXT_COLS) {
            next_col = 0;
            if (++next_row == TEXT_ROWS) next_row = 0;
        }
        if (proto_dirty[r][c]) {
            /* clear first: an ISR update after this re-marks the cell */
            proto_dirty[r][c] = 0;
            text_display_draw_cell(r, c, proto_chars[r][c], charset);
            drawn++;
        }
    }
}
