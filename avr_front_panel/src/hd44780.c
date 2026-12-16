#include "hd44780.h"

#include "font.h"
#include "hal.h"

#define CMD_CLEAR 0x01
#define CMD_ENTRY_INC 0x06    /* increment, no shift */
#define CMD_DISPLAY_OFF 0x08
#define CMD_DISPLAY_ON 0x0C   /* no cursor, no blink */
#define CMD_FUNC_8BIT 0x30
#define CMD_FUNC_8BIT_2LINE 0x38 /* 5x8 font */
#define CMD_SET_CGRAM 0x40
#define CMD_SET_DDRAM 0x80

/* DDRAM address of the first cell of each row on a 20x4 module */
static const uint8_t row_addr[HD44780_ROWS] = {0x00, 0x40, 0x14, 0x54};

/* DDRAM address the controller will use next, 0xFF = unknown (after a
   CGRAM write): lets consecutive cells skip the set-address command */
static uint8_t next_addr = 0xFF;

static void cmd(uint8_t c) { hal_lcd_write(0, 0, c); }

void hd44780_load_cgram(uint8_t set) {
    cmd(CMD_SET_CGRAM);
    /* slot s holds char code s; codes 1..8 -> slots 1..7, 0 (code 8 mirrors 0) */
    for (uint8_t slot = 0; slot < 8; slot++) {
        const uint8_t *g = font_cgram[set ? 1 : 0][slot ? slot - 1 : 7];
        uint8_t cols[FONT_W];
        for (uint8_t c = 0; c < FONT_W; c++) cols[c] = PGM_BYTE(&g[c]);
        /* the font is column bytes (bit 0 = top row), CGRAM is row bytes
           (bit 4 = left column) */
        for (uint8_t r = 0; r < 8; r++) {
            uint8_t v = 0;
            for (uint8_t c = 0; c < FONT_W; c++)
                if ((cols[c] >> r) & 1) v |= (uint8_t)(0x10 >> c);
            hal_lcd_write(0, 1, v);
        }
    }
    next_addr = 0xFF; /* the address counter now points into CGRAM */
}

void hd44780_put(uint8_t row, uint8_t col, uint8_t ch) {
    const uint8_t addr = (uint8_t)(row_addr[row & 3] + col);
    if (addr != next_addr) cmd((uint8_t)(CMD_SET_DDRAM | addr));
    hal_lcd_write(0, 1, ch);
    next_addr = (uint8_t)(addr + 1);
}

void hd44780_init(void) {
    /* datasheet "initialization by instruction" for 8-bit mode */
    hal_delay_ms(50); /* > 40 ms after VDD reaches 2.7 V */
    cmd(CMD_FUNC_8BIT);
    hal_delay_ms(5);
    cmd(CMD_FUNC_8BIT);
    hal_delay_ms(1);
    cmd(CMD_FUNC_8BIT);
    cmd(CMD_FUNC_8BIT_2LINE);
    cmd(CMD_DISPLAY_OFF);
    cmd(CMD_CLEAR);
    hal_delay_ms(2); /* clear takes 1.52 ms */
    cmd(CMD_ENTRY_INC);
    hd44780_load_cgram(0);
    cmd(CMD_DISPLAY_ON);
}
