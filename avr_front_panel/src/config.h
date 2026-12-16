/**
 * config.h - pins, display options and timing.
 *
 * Wiring (Arduino Nano / bare ATmega328P @ 16 MHz):
 *
 *   shared 8-bit bus      DB0-DB3 = PB0-PB3 (D8-D11)
 *                         DB4-DB7 = PD4-PD7 (D4-D7)
 *     -> KS0108 DB0-DB7, LED latch D0-D7, button latch Q0-Q7
 *
 *   KS0108  D/I  PD2 (D2)     E    PD3 (D3)
 *           CS1  PB4 (D12)    CS2  PB5 (D13)
 *           R/W  -> GND (write only)    RST -> RC / MCU reset
 *
 *   button latch (74HC573)  OE  PC0 (A0)  active low, 10k pull-up
 *                           LE  -> VCC (transparent = tri-state buffer)
 *                           D0-D7 <- TP223 outputs (see BTN_* below)
 *   LED latch (74HC573)     LE  PC1 (A1)  active high, 10k pull-down
 *                           OE  -> GND
 *                           Q0-Q7 -> LEDs (see LED_* below)
 *
 *   I2C slave               SDA PC4 (A4)   SCL PC5 (A5)
 *
 *   mode switch             PC2 (A2) internal pull-up, read at power-up:
 *                           open = I2C slave (normal), closed to GND = direct link
 *
 *   PD0/PD1 (D0/D1): bootloader, and the direct link (serial over USB).
 */
#pragma once

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

/* ---- I2C ---- */
#define PANEL_I2C_ADDR 0x08

/* ---- direct link: the simulator talks the bridge protocol over the
   serial port instead of I2C (see bridge_link.h) ---- */
#ifndef DIRECT_LINK_BAUD
#define DIRECT_LINK_BAUD 115200UL
#endif

/* ---- display: 0 = KS0108 128x64 graphic, 1 = HD44780 20x4 text ----
   Both sit on the shared bus with R/W to GND: KS0108 D/I or HD44780 RS
   on PD2, E on PD3. CS1/CS2 (PB4/PB5) are only used by the KS0108.
   Select with -DDISPLAY_HD44780=1 (see platformio.ini). */
#ifndef DISPLAY_HD44780
#define DISPLAY_HD44780 0
#endif
/* HD44780: time after each write (37 us typ., no busy flag) */
#ifndef HD44780_WRITE_DELAY_US
#define HD44780_WRITE_DELAY_US 50
#endif

/* ---- KS0108 ---- */
/* Modules differ: CS active high or low, and sometimes the halves swapped. */
#ifndef KS0108_CS_ACTIVE_LOW
#define KS0108_CS_ACTIVE_LOW 0
#endif
#ifndef KS0108_CS_SWAP
#define KS0108_CS_SWAP 0
#endif
/* time after each write: no busy-flag reading because R/W is tied low */
#ifndef KS0108_WRITE_DELAY_US
#define KS0108_WRITE_DELAY_US 5
#endif

/* ---- text layout: 20x4 cells of 6x8 px (5 px glyph + 1 px gap) ---- */
#define TEXT_COLS 20
#define TEXT_ROWS 4
#ifndef TEXT_X0
#define TEXT_X0 4 /* (128 - 20 * 6) / 2: centred, halves meet between cells 9 and 10 */
#endif
/* 1: glyphs scaled 1x2 -> 4 rows of 16 px fill the screen
   0: normal 8 px glyphs on every other page (rows on pages 1, 3, 5, 7) */
#ifndef TEXT_DOUBLE_HEIGHT
#define TEXT_DOUBLE_HEIGHT 1
#endif
/* how many changed cells are redrawn per main-loop pass */
#define TEXT_CELLS_PER_PASS 4

/* ---- button latch inputs (bit = latch input Dn) ----
   bits 2..5 are the panel protocol's own button bits, so they map 1:1 */
#define BTN_WHEEL_RIGHT 0x01 /* replaces the rotary wheel: one step per press, auto-repeat */
#define BTN_WHEEL_LEFT 0x02
#define BTN_RIGHT 0x04
#define BTN_MIDDLE 0x08
#define BTN_LEFT 0x10
#define BTN_POWER 0x20
#define BTN_PANEL_MASK 0x3C
/* TP223 default: active high. Set to 1 for active-low buttons / TP223 with jumper A. */
#ifndef BUTTON_ACTIVE_LOW
#define BUTTON_ACTIVE_LOW 0
#endif
#define BUTTON_SCAN_MS 5
#define WHEEL_REPEAT_DELAY_MS 400
#define WHEEL_REPEAT_RATE_MS 100
#define WHEEL_MAX_PENDING 8

/* ---- LED latch outputs = byte 4 of the panel protocol, bit for bit ---- */
#define LED_PUMP 0x02
#define LED_POWER 0x04
#define LED_WARMWATER 0x08
#define LED_ALARM 0x10
#define LED_ADDHEAT 0x20
#define LED_BACKLIGHT 0x40 /* drive the backlight through a MOSFET/transistor! */
#define LED_OUTPUT_MASK 0x7E
/* original PIC panel (v0.50, 4 MHz): TMR0 1:256, reload 0x3D -> 195 counts,
   x2 x10 -> phase toggles every 998400 us: 1 s on, 1 s off */
#define BLINK_HALF_PERIOD_MS 1000

/* ---- watchdog: only with Optiboot (the old Nano bootloader loops on WDT resets) ---- */
#ifndef USE_WATCHDOG
#define USE_WATCHDOG 0
#endif
