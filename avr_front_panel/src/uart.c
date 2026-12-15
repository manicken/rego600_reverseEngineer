#ifdef __AVR__

#include "config.h"

#include <avr/interrupt.h>
#include <avr/io.h>

#include "uart.h"

#define RX_RING 128 /* power of two */

static volatile uint8_t rx_buf[RX_RING];
static volatile uint8_t rx_head, rx_tail;
static volatile uint16_t overruns;
static volatile uint16_t rx_bytes, rx_errors;

ISR(USART_RX_vect) {
    /* the error flags belong to the byte in UDR0: read them first */
    if (UCSR0A & (_BV(FE0) | _BV(DOR0))) rx_errors++;
    const uint8_t b = UDR0;
    rx_bytes++;
    const uint8_t next = (uint8_t)((rx_head + 1) & (RX_RING - 1));
    if (next == rx_tail) {
        overruns++;
        return;
    }
    rx_buf[rx_head] = b;
    rx_head = next;
}

void uart_init(uint32_t baud) {
    /* double speed: 115200 @ 16 MHz -> UBRR 16, +2.1 % (instead of -3.5 %) */
    UCSR0A = _BV(U2X0);
    const uint16_t ubrr = (uint16_t)((F_CPU / 8UL + baud / 2) / baud - 1);
    UBRR0H = (uint8_t)(ubrr >> 8);
    UBRR0L = (uint8_t)ubrr;
    UCSR0C = _BV(UCSZ01) | _BV(UCSZ00); /* 8N1 */
    UCSR0B = _BV(RXEN0) | _BV(TXEN0) | _BV(RXCIE0);
}

int16_t uart_getc(void) {
    if (rx_head == rx_tail) return -1;
    const uint8_t b = rx_buf[rx_tail];
    rx_tail = (uint8_t)((rx_tail + 1) & (RX_RING - 1));
    return b;
}

void uart_write(const uint8_t *data, size_t len) {
    while (len--) {
        while (!(UCSR0A & _BV(UDRE0))) {
        }
        UDR0 = *data++;
    }
}

void uart_stats(uint16_t *bytes, uint16_t *errors) {
    const uint8_t sreg = SREG;
    cli();
    *bytes = rx_bytes;
    *errors = rx_errors;
    SREG = sreg;
}

uint16_t uart_overruns(void) {
    uint16_t v;
    const uint8_t sreg = SREG;
    cli();
    v = overruns;
    SREG = sreg;
    return v;
}

#endif /* __AVR__ */
