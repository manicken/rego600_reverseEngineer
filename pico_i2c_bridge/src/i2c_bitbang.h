/**
 * i2c_bitbang.h - bit-level I2C master with open-drain emulation.
 *
 * Every bus phase is a separate call (START, one byte, STOP), which is
 * what the raw bridge protocol needs: the RP2040 hardware I2C block can't
 * do an address-only phase or hold the bus between bytes on command.
 *
 * Conventions:
 *   idle      : SDA and SCL released (high)
 *   after START / after any byte: SCL held LOW by us, SDA released.
 *   The bus may stay like that for as long as the host needs; a master
 *   is always allowed to pause with SCL low.
 *
 * Clock stretching is honoured on every SCL release (wait for SCL high,
 * with a timeout). While waiting, the optional idle hook is called so USB
 * stays serviced.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BB_OK = 0,              // ACK / done
    BB_NACK = 1,
    BB_BUS_ERROR = 2,       // line stuck low, lost arbitration, ...
    BB_STRETCH_TIMEOUT = 3, // slave held SCL low too long
} bb_status_t;

typedef struct {
    unsigned sda;
    unsigned scl;
    uint32_t half_cycles;        // sys clock cycles per half SCL period
    uint32_t stretch_timeout_us; // max time a slave may hold SCL low
    void (*idle_hook)(void);     // called while waiting for a stretching slave
} bb_i2c_t;

void bb_init(bb_i2c_t *bus, unsigned sda, unsigned scl, uint32_t freq_hz,
             uint32_t stretch_timeout_us, bool internal_pullups);

/** (repeated) START. repeated = the bus is ours already (SCL low). */
bb_status_t bb_start(bb_i2c_t *bus, bool repeated);

/** clock out one byte, returns BB_OK on ACK, BB_NACK on NACK */
bb_status_t bb_write_byte(bb_i2c_t *bus, uint8_t byte);

/** clock in one byte, then send ACK (ack=true) or NACK */
bb_status_t bb_read_byte(bb_i2c_t *bus, uint8_t *byte, bool ack);

/** STOP (falls back to bus recovery if a slave keeps SDA low) */
bb_status_t bb_stop(bb_i2c_t *bus);

/** up to 9 clocks until SDA is released, then START+STOP. Leaves the bus idle. */
bb_status_t bb_recover(bb_i2c_t *bus);

/** both lines high? */
bool bb_bus_idle(const bb_i2c_t *bus);
