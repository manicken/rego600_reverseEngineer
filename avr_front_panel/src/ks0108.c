#include "ks0108.h"

#include "hal.h"

#define CMD_DISPLAY_ON 0x3F
#define CMD_START_LINE 0xC0 /* | line 0..63 */
#define CMD_SET_PAGE 0xB8   /* | page 0..7 */
#define CMD_SET_Y 0x40      /* | column 0..63 */

static inline uint8_t chip_of(uint8_t x) { return x >> 6; }

void ks0108_goto(uint8_t page, uint8_t x) {
    const uint8_t chip = chip_of(x);
    hal_lcd_write(chip, 0, (uint8_t)(CMD_SET_PAGE | (page & 7)));
    hal_lcd_write(chip, 0, (uint8_t)(CMD_SET_Y | (x & 63)));
}

void ks0108_data(uint8_t x, uint8_t value) {
    hal_lcd_write(chip_of(x), 1, value);
}

void ks0108_clear(void) {
    for (uint8_t chip = 0; chip < 2; chip++) {
        for (uint8_t page = 0; page < KS0108_PAGES; page++) {
            hal_lcd_write(chip, 0, (uint8_t)(CMD_SET_PAGE | page));
            hal_lcd_write(chip, 0, CMD_SET_Y);
            for (uint8_t i = 0; i < 64; i++) hal_lcd_write(chip, 1, 0x00);
        }
    }
}

void ks0108_init(void) {
    for (uint8_t chip = 0; chip < 2; chip++) {
        hal_lcd_write(chip, 0, CMD_DISPLAY_ON);
        hal_lcd_write(chip, 0, CMD_START_LINE);
    }
    ks0108_clear();
}
