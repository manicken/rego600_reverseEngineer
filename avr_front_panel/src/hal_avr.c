/**
 * hal_avr.c - ATmega328P: shared data bus, KS0108 control, the two
 * 74HC573 latches and a 1 ms timer. Pin map in config.h.
 *
 * Only the main loop touches the bus pins (the I2C ISR never does), so
 * the read-modify-write port accesses below need no interrupt locking.
 */
#ifdef __AVR__

#include "config.h"

#include <avr/interrupt.h>
#include <avr/io.h>
#include <util/delay.h>

#include "hal.h"

/* data bus: DB0-3 = PB0-3, DB4-7 = PD4-7 */
#define BUS_B_MASK 0x0F
#define BUS_D_MASK 0xF0

/* control */
#define LCD_DI_BIT PD2
#define LCD_E_BIT PD3
#define LCD_CS1_BIT PB4
#define LCD_CS2_BIT PB5
#define BTN_OE_BIT PC0 /* active low */
#define LED_LE_BIT PC1 /* active high */
#define MODE_SW_BIT PC2 /* closed to GND = direct link */

static volatile uint16_t ms_ticks;

ISR(TIMER0_COMPA_vect) {
    ms_ticks++;
}

uint16_t hal_millis(void) {
    uint16_t t;
    uint8_t sreg = SREG;
    cli();
    t = ms_ticks;
    SREG = sreg;
    return t;
}

static inline void bus_output(void) {
    DDRB |= BUS_B_MASK;
    DDRD |= BUS_D_MASK;
}

static inline void bus_input(void) {
    DDRB &= (uint8_t)~BUS_B_MASK;
    DDRD &= (uint8_t)~BUS_D_MASK;
    PORTB &= (uint8_t)~BUS_B_MASK; /* no pull-ups: the latch drives the bus */
    PORTD &= (uint8_t)~BUS_D_MASK;
}

static inline void bus_put(uint8_t v) {
    PORTB = (uint8_t)((PORTB & ~BUS_B_MASK) | (v & BUS_B_MASK));
    PORTD = (uint8_t)((PORTD & ~BUS_D_MASK) | (v & BUS_D_MASK));
}

static inline uint8_t bus_get(void) {
    return (uint8_t)((PINB & BUS_B_MASK) | (PIND & BUS_D_MASK));
}

/* select one KS0108 half (or none with chip = 0xFF) */
static inline void lcd_select(uint8_t chip) {
#if DISPLAY_HD44780
    (void)chip; /* CS1/CS2 unused, stay low */
#else
#if KS0108_CS_SWAP
    if (chip < 2) chip ^= 1;
#endif
    uint8_t cs1 = chip == 0, cs2 = chip == 1;
#if KS0108_CS_ACTIVE_LOW
    cs1 = !cs1;
    cs2 = !cs2;
#endif
    if (cs1) PORTB |= _BV(LCD_CS1_BIT); else PORTB &= (uint8_t)~_BV(LCD_CS1_BIT);
    if (cs2) PORTB |= _BV(LCD_CS2_BIT); else PORTB &= (uint8_t)~_BV(LCD_CS2_BIT);
#endif
}

void hal_init(void) {
    /* control pins idle: E low, OE high (button latch off), LE low */
    PORTD &= (uint8_t)~(_BV(LCD_E_BIT) | _BV(LCD_DI_BIT));
    DDRD |= _BV(LCD_E_BIT) | _BV(LCD_DI_BIT);
    DDRB |= _BV(LCD_CS1_BIT) | _BV(LCD_CS2_BIT);
    lcd_select(0xFF);
    PORTC |= _BV(BTN_OE_BIT);
    PORTC &= (uint8_t)~_BV(LED_LE_BIT);
    DDRC |= _BV(BTN_OE_BIT) | _BV(LED_LE_BIT);

    bus_put(0);
    bus_output();

    /* Timer0: CTC, /64, 250 counts -> 1 kHz */
    TCCR0A = _BV(WGM01);
    TCCR0B = _BV(CS01) | _BV(CS00);
    OCR0A = 249;
    TIMSK0 = _BV(OCIE0A);
}

bool hal_direct_link_selected(void) {
    DDRC &= (uint8_t)~_BV(MODE_SW_BIT);
    PORTC |= _BV(MODE_SW_BIT); /* pull-up */
    _delay_us(50);             /* let the line settle */
    return !(PINC & _BV(MODE_SW_BIT));
}

void hal_lcd_write(uint8_t chip, uint8_t di, uint8_t value) {
    if (di) PORTD |= _BV(LCD_DI_BIT); else PORTD &= (uint8_t)~_BV(LCD_DI_BIT);
    lcd_select(chip);
    bus_put(value);
    _delay_us(0.2);                 /* address setup tAS >= 140 ns */
    PORTD |= _BV(LCD_E_BIT);
    _delay_us(0.6);                 /* E high tWH >= 450 ns */
    PORTD &= (uint8_t)~_BV(LCD_E_BIT); /* data latched on the falling edge */
#if DISPLAY_HD44780
    _delay_us(HD44780_WRITE_DELAY_US); /* no busy flag: R/W is tied low */
#else
    _delay_us(KS0108_WRITE_DELAY_US); /* no busy flag: R/W is tied low */
#endif
}

void hal_delay_ms(uint16_t ms) {
    while (ms--) _delay_ms(1);
}

uint8_t hal_buttons_read(void) {
    /* order matters: release the bus BEFORE the latch drives it */
    bus_input();
    PORTC &= (uint8_t)~_BV(BTN_OE_BIT);
    _delay_us(1);
    const uint8_t v = bus_get();
    PORTC |= _BV(BTN_OE_BIT);
    _delay_us(0.5); /* latch output disable time */
    bus_output();
    return v;
}

void hal_leds_write(uint8_t value) {
    bus_put(value);
    PORTC |= _BV(LED_LE_BIT);
    _delay_us(1);
    PORTC &= (uint8_t)~_BV(LED_LE_BIT); /* latched on the falling edge of LE */
}

#endif /* __AVR__ */
