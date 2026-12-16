/**
 * hd44780_test.c - the HD44780 display path on a PC against a simulated
 * HD44780 (DDRAM + CGRAM, 8-bit writes). Prints the 20x4 screen.
 *
 *   gcc -std=c11 -Wall -DDISPLAY_HD44780=1 -I../src hd44780_test.c ../src/panel_proto.c \
 *       ../src/panel_io.c ../src/text_display.c ../src/hd44780.c -o hd44780_test
 */
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "font.h"
#include "hal.h"
#include "panel_proto.h"
#include "text_display.h"

/* ---------------- simulated HD44780 ---------------- */
static uint8_t ddram[128], cgram[64];
static uint8_t ac;          /* address counter */
static int ac_in_cgram;
static int lcd_writes, addr_cmds, func_8bit_2line, display_on;

void hal_init(void) {}
uint16_t hal_millis(void) { return 0; }
uint8_t hal_buttons_read(void) { return 0; }
void hal_leds_write(uint8_t v) { (void)v; }
void hal_delay_ms(uint16_t ms) { (void)ms; }

void hal_lcd_write(uint8_t chip, uint8_t rs, uint8_t v) {
    (void)chip;
    lcd_writes++;
    if (rs) {
        if (ac_in_cgram) { cgram[ac & 63] = v & 0x1F; ac = (ac + 1) & 63; }
        else { ddram[ac & 127] = v; ac = (ac + 1) & 127; }
    } else if (v & 0x80) { ac = v & 0x7F; ac_in_cgram = 0; addr_cmds++; }
    else if (v & 0x40) { ac = v & 0x3F; ac_in_cgram = 1; }
    else if ((v & 0xE0) == 0x20) { if (v == 0x38) func_8bit_2line = 1; }
    else if ((v & 0xF8) == 0x08) display_on = (v & 4) != 0;
    else if (v == 0x01) { memset(ddram, ' ', sizeof ddram); ac = 0; ac_in_cgram = 0; }
}

static const uint8_t row_addr[4] = {0x00, 0x40, 0x14, 0x54};
static uint8_t cell(int r, int c) { return ddram[row_addr[r] + c]; }

static void dump(const char *title) {
    printf("\n%s\n+--------------------+\n", title);
    for (int r = 0; r < 4; r++) {
        putchar('|');
        for (int c = 0; c < 20; c++) {
            uint8_t ch = cell(r, c);
            putchar(ch >= 0x20 && ch < 0x7F ? ch : (ch <= 8 ? '0' + ch : '?'));
        }
        printf("|\n");
    }
    printf("+--------------------+\n");
}

/* CGRAM slot s (8 row bytes) must match the column font of char code s (code 8 = slot 0) */
static int cgram_matches(int set) {
    for (int slot = 0; slot < 8; slot++) {
        const uint8_t *g = font_cgram[set][slot ? slot - 1 : 7];
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < FONT_W; c++) {
                int want = (g[c] >> r) & 1, got = (cgram[slot * 8 + r] >> (4 - c)) & 1;
                if (want != got) return 0;
            }
    }
    return 1;
}

static int fails;
static void check(const char *what, int ok) {
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static void i2c_write5(uint8_t row, uint8_t col, uint8_t ch, uint8_t b4, uint8_t b5) {
    proto_rx_start();
    proto_rx_byte(row); proto_rx_byte(col); proto_rx_byte(ch); proto_rx_byte(b4); proto_rx_byte(b5);
}
static void flush_display(void) { for (int i = 0; i < 40; i++) text_display_task(); }

int main(void) {
    proto_init();
    text_display_init();
    check("init: 8-bit, 2-line mode", func_8bit_2line);
    check("init: display on", display_on);
    check("init: CGRAM = normal set", cgram_matches(0));

    proto_put_string(0, 3, "REGO600 panel");
    proto_put_string(3, 6, "addr 0x08");
    flush_display();
    dump("splash");
    check("splash row 0", memcmp(&ddram[row_addr[0] + 3], "REGO600 panel", 13) == 0);
    check("splash row 3 (DDRAM 0x54..)", memcmp(&ddram[row_addr[3] + 6], "addr 0x08", 9) == 0);

    /* a full row: one address command, then auto-increment */
    i2c_write5(1, 1, ' ', 0, 0); /* first write clears the splash (all 80 cells) */
    flush_display();
    addr_cmds = 0;
    for (int c = 0; c < 20; c++) i2c_write5(3, (uint8_t)(c + 1), (uint8_t)('A' + c), 0, 0);
    flush_display();
    check("row 2 (DDRAM 0x14..) written", memcmp(&ddram[row_addr[2]], "ABCDEFGHIJKLMNOPQRST", 20) == 0);
    check("consecutive cells skip the address command", addr_cmds <= 2);

    /* REGO codes go out unchanged (A00 ROM: 0xDF degree, 0xE1 a-umlaut) */
    i2c_write5(3, 1, 0xDF, 0, 0);
    i2c_write5(3, 2, 0xE1, 0, 0);
    i2c_write5(3, 3, 0x08, 0, 0); /* CGRAM char 8 */
    flush_display();
    check("0xDF / 0xE1 / 0x08 written as is", cell(2, 0) == 0xDF && cell(2, 1) == 0xE1 && cell(2, 2) == 0x08);

    /* charset switch: CGRAM reloaded, then writing still lands in DDRAM */
    i2c_write5(2, 1, 0x01, 0x80, 0);
    flush_display();
    check("bars set in CGRAM after byte4 bit 7", cgram_matches(1));
    check("char after CGRAM reload lands in DDRAM", cell(1, 0) == 0x01 && !ac_in_cgram);
    i2c_write5(2, 2, 'x', 0x00, 0);
    flush_display();
    check("back to the normal set", cgram_matches(0) && cell(1, 1) == 'x');
    dump("after writes");

    printf("\nHD44780 writes in total: %d\n%s\n", lcd_writes, fails ? "FAILED" : "all passed");
    return fails != 0;
}
