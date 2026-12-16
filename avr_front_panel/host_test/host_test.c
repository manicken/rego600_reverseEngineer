/**
 * host_test.c - runs the panel logic on a PC against a simulated KS0108
 * and checks the I2C protocol rules. Prints the screen as ASCII art.
 *
 *   gcc -std=c11 -Wall -I../src host_test.c ../src/panel_proto.c \
 *       ../src/panel_io.c ../src/text_display.c ../src/ks0108.c -o host_test
 */
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "hal.h"
#include "panel_io.h"
#include "panel_proto.h"
#include "text_display.h"

/* ---------------- simulated KS0108 (two halves) ---------------- */
static uint8_t vram[2][8][64];
static uint8_t page_reg[2], y_reg[2];
static int lcd_writes;

void hal_init(void) {}
uint16_t hal_millis(void) { return 0; }
uint8_t hal_buttons_read(void) { return 0; }
void hal_leds_write(uint8_t v) { (void)v; }

void hal_lcd_write(uint8_t chip, uint8_t di, uint8_t v) {
    lcd_writes++;
    if (di) {
        vram[chip][page_reg[chip]][y_reg[chip]] = v;
        y_reg[chip] = (y_reg[chip] + 1) & 63;
    } else if ((v & 0xF8) == 0xB8) page_reg[chip] = v & 7;
    else if ((v & 0xC0) == 0x40) y_reg[chip] = v & 63;
}

static int pixel(int x, int y) { return (vram[x >> 6][y >> 3][x & 63] >> (y & 7)) & 1; }

static void dump(const char *title) {
    printf("\n%s\n+", title);
    for (int x = 0; x < 128; x++) putchar(x == 64 ? '|' : '-');
    printf("+\n");
    for (int y = 0; y < 64; y++) {
        putchar('|');
        for (int x = 0; x < 128; x++) putchar(pixel(x, y) ? '#' : (x == 64 ? ':' : ' '));
        printf("|\n");
    }
}

static void flush_display(void) {
    for (int i = 0; i < 40; i++) text_display_task();
}

/* ---------------- I2C master helpers ---------------- */
static void i2c_write5(uint8_t row, uint8_t col, uint8_t ch, uint8_t b4, uint8_t b5) {
    proto_rx_start();
    proto_rx_byte(row); proto_rx_byte(col); proto_rx_byte(ch); proto_rx_byte(b4); proto_rx_byte(b5);
}
static void i2c_puts(uint8_t row, uint8_t col, const char *s, uint8_t b4) {
    while (*s) i2c_write5(row, col++, (uint8_t)*s++, b4, 0);
}
static void i2c_read2(uint8_t *a, uint8_t *b) {
    *a = proto_tx_start();
    *b = proto_tx_next();
}

static int fails;
static void check(const char *name, int ok) {
    if (!ok) fails++;
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", name);
}

int main(void) {
    proto_init();
    panel_io_init();
    text_display_init();
    proto_put_string(0, 3, "REGO600 panel");
    flush_display();
    dump("splash");

    /* -------- display through the protocol -------- */
    i2c_puts(1, 1, "Radiator 40.5 C", 0x04);
    i2c_puts(2, 1, "0123456789ABCDEFGHIJ", 0x04); /* full row: cells 9|10 meet at x=64 */
    i2c_write5(3, 1, 0x01, 0x04, 0); /* CGRAM char 1, normal set */
    i2c_write5(3, 2, 0x02, 0x04, 0);
    i2c_puts(4, 15, "Meny>", 0x04);
    i2c_write5(9, 30, 'X', 0x04, 0); /* out of range: ignored */
    flush_display();
    dump("after I2C writes (normal charset)");
    check("splash replaced", proto_chars[0][0] == 'R' && proto_chars[0][15] == ' ');
    {   /* '9' (cell 9) ends left of x=64, 'A' (cell 10) starts at x=64 */
        int left = 0, right = 0;
        for (int y = 16; y < 32; y++) { left |= pixel(62, y) | pixel(58, y); right |= pixel(64, y) | pixel(68, y); }
        check("row 2: cells meet at the KS0108 boundary, both halves drawn", left && right);
    }

#if TEXT_X0 != 4
    {   /* odd offset: a cell crosses x=64 - both halves must get their columns */
        memset(vram, 0, sizeof(vram));
        const int cell = (64 - TEXT_X0) / 6; /* the cell containing x=64 */
        text_display_draw_cell(0, (uint8_t)cell, 0xFF, 0); /* 0xFF = all pixels on */
        const int x0 = TEXT_X0 + cell * 6;
        int ok = 1;
        for (int x = x0; x < x0 + 5; x++) ok &= pixel(x, 0) && pixel(x, 15);
        ok &= !pixel(x0 + 5, 0) && !pixel(x0 - 1, 0);
        check("cell across x=64 drawn on both halves", ok && x0 < 64 && x0 + 5 > 64);
        dump("odd TEXT_X0: block char across the boundary");
        return fails != 0;
    }
#endif
    i2c_write5(3, 3, ' ', 0x84, 0); /* switch to the bars charset */
    flush_display();
    dump("bars charset (chars 1,2 on row 3 change, like a real HD44780)");

    /* -------- buttons / wheel -------- */
    uint8_t a, b;
    i2c_read2(&a, &b);
    check("idle read A=00 B=00", a == 0 && b == 0);

    panel_io_buttons(BTN_MIDDLE, 0);
    i2c_read2(&a, &b);
    check("middle held: A=08 B=08", a == 0x08 && b == 0x08);
    i2c_read2(&a, &b);
    check("still held: A stays 08", a == 0x08 && b == 0x08);
    panel_io_buttons(0, 10);
    i2c_read2(&a, &b);
    check("released: A=08 once, B=00", a == 0x08 && b == 0x00);
    i2c_read2(&a, &b);
    check("then A=00", a == 0x00 && b == 0x00);

    /* a short tap between two reads is not lost */
    panel_io_buttons(BTN_POWER, 20);
    panel_io_buttons(0, 25);
    i2c_read2(&a, &b);
    check("short tap reported: A=20 B=00", a == 0x20 && b == 0x00);
    i2c_read2(&a, &b);
    check("and cleared", a == 0x00);

    /* wheel: one step per press, queued, then auto-repeat */
    panel_io_buttons(BTN_WHEEL_LEFT, 100);
    panel_io_buttons(0, 105);
    panel_io_buttons(BTN_WHEEL_LEFT, 110);
    panel_io_buttons(0, 115);
    i2c_read2(&a, &b);
    check("wheel left: A=01 B=81", a == 0x01 && b == 0x81);
    i2c_read2(&a, &b);
    check("2nd queued step", a == 0x01 && b == 0x81);
    i2c_read2(&a, &b);
    check("queue empty", a == 0x00 && b == 0x00);

    panel_io_buttons(BTN_WHEEL_RIGHT, 1000);  /* 1 step */
    for (uint16_t t = 1005; t <= 1000 + WHEEL_REPEAT_DELAY_MS + 3 * WHEEL_REPEAT_RATE_MS; t += 5)
        panel_io_buttons(BTN_WHEEL_RIGHT, t);     /* + 4 repeats */
    panel_io_buttons(0, 2000);
    int steps = 0;
    for (;;) {
        i2c_read2(&a, &b);
        if (a != 0x01) break;
        if (b != 0x01) { steps = -100; break; }
        steps++;
    }
    check("wheel right held: 1 + 4 repeat steps, B=01", steps == 5);

    /* -------- LEDs -------- */
    i2c_write5(1, 1, 'R', 0x40 | 0x04 | 0x10, 0x10); /* backlight OFF (active low), power, alarm blinking */
    panel_io_init(); /* restart the blink phase */
    check("leds start in off-phase", panel_io_leds(100) == 0x04);
    check("leds on-phase", panel_io_leds(BLINK_HALF_PERIOD_MS + 100) == (0x04 | 0x10));
    check("leds off-phase again", panel_io_leds(2 * BLINK_HALF_PERIOD_MS + 100) == 0x04);
    /* across the 16-bit millisecond wrap: phases stay whole */
    panel_io_init();
    {
        const uint16_t t0 = (uint16_t)(65536UL - BLINK_HALF_PERIOD_MS / 2);
        check("wrap: off", panel_io_leds(t0) == 0x04);
        check("wrap: still off after wrap", panel_io_leds((uint16_t)(t0 + BLINK_HALF_PERIOD_MS - 1)) == 0x04);
        check("wrap: on", panel_io_leds((uint16_t)(t0 + BLINK_HALF_PERIOD_MS)) == (0x04 | 0x10));
    }
    i2c_write5(1, 1, 'R', 0x04, 0x00); /* backlight bit clear = backlight on */
    check("backlight bit clear -> Q6 high", panel_io_leds(0) == (0x40 | 0x04));
    check("charset bit not on the latch", (panel_io_leds(0) & 0x80) == 0);

    printf("\nKS0108 writes in total: %d\n%s\n", lcd_writes, fails ? "FAILED" : "all passed");
    return fails != 0;
}
