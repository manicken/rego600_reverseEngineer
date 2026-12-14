/**
 * twi_slave.c - ATmega328P hardware TWI as I2C slave, byte by byte.
 *
 * The TWI hardware holds SCL low (clock stretching) from the moment TWINT
 * is set until the ISR clears it, so every byte is answered at the exact
 * moment the master clocks it - like the original PIC panel. The ISR only
 * hands bytes to panel_proto (RAM only, a few us).
 */
#ifdef __AVR__

#include "config.h"

#include <avr/interrupt.h>
#include <avr/io.h>
#include <util/twi.h>

#include "panel_proto.h"

#define TWCR_ACK (_BV(TWINT) | _BV(TWEN) | _BV(TWIE) | _BV(TWEA))

void twi_slave_init(uint8_t address7) {
    /* no internal pull-ups: the bus has its own (ISO1640 side 2 / REGO board) */
    PORTC &= (uint8_t)~(_BV(PC4) | _BV(PC5));
    TWAR = (uint8_t)(address7 << 1); /* no general call */
    TWCR = _BV(TWEN) | _BV(TWIE) | _BV(TWEA);
}

ISR(TWI_vect) {
    switch (TW_STATUS) {
        /* ---- master writes to us ---- */
        case TW_SR_SLA_ACK:
        case TW_SR_ARB_LOST_SLA_ACK:
            proto_rx_start();
            break;
        case TW_SR_DATA_ACK:
            proto_rx_byte(TWDR);
            break;
        case TW_SR_DATA_NACK:
        case TW_SR_STOP:
            break;

        /* ---- master reads from us ---- */
        case TW_ST_SLA_ACK:
        case TW_ST_ARB_LOST_SLA_ACK:
            TWDR = proto_tx_start();
            break;
        case TW_ST_DATA_ACK:
            TWDR = proto_tx_next();
            break;
        case TW_ST_DATA_NACK: /* master is done */
        case TW_ST_LAST_DATA:
            break;

        case TW_BUS_ERROR:
            /* release the bus and reset the TWI state machine */
            TWCR = _BV(TWINT) | _BV(TWSTO) | _BV(TWEN) | _BV(TWIE) | _BV(TWEA);
            return;

        default:
            break;
    }
    TWCR = TWCR_ACK; /* always ACK: the real panel accepts any length */
}

#endif /* __AVR__ */
