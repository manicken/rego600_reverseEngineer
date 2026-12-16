/**
 * mitm_core.h - the platform independent part of panel_mitm (see ../DESIGN.md).
 *
 * One instance, plain C, no hardware access. The platform layer feeds it
 * events and carries out the jobs it hands out:
 *
 *   bus R (controller side, we are slave 0x08) - from the I2C slave ISR:
 *     mitm_slave_write_begin / _write_byte / _read_begin / _read_byte / _stop
 *   bus P (panel side, we are master) - from the main loop:
 *     mitm_panel_next_job -> do the transfer -> mitm_panel_write_done / _read_done
 *   UART to the host - from the main loop:
 *     mitm_uart_rx (bytes in), mitm_uart_tx (next byte out, -1 = none)
 *   time: mitm_tick (main loop)
 *
 * A read from the controller is answered in three steps: _read_begin (the
 * slave now stretches SCL), the main loop gets a MITM_JOB_READ, reads the
 * panel and calls mitm_panel_read_done, then loads mitm_slave_read_byte()
 * (byte A) into the slave and releases SCL. Byte B comes from the ISR with
 * the next mitm_slave_read_byte().
 *
 * Locking: the slave functions may run in an ISR; the core protects its
 * own shared state with MITM_CRITICAL_BEGIN/END (see mitm_core.c).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MITM_PROTO_VERSION 1
#define MITM_ROWS 4
#define MITM_COLS 20

#define MITM_BTN_RIGHT 0x04
#define MITM_BTN_MIDDLE 0x08
#define MITM_BTN_LEFT 0x10
#define MITM_BTN_POWER 0x20
#define MITM_BTN_MASK 0x3C

/** injected buttons are released if the host does not refresh them */
#ifndef MITM_HOLD_TIMEOUT_MS
#define MITM_HOLD_TIMEOUT_MS 15000u
#endif

typedef enum {
    MITM_PLATFORM_AVR = 0,
    MITM_PLATFORM_PICO = 1,
} mitm_platform_t;

/** result of a transfer on bus P (also the payload of the P frame) */
typedef enum {
    MITM_PANEL_OK = 0,
    MITM_PANEL_NO_ANSWER = 1, /* NACK */
    MITM_PANEL_BUS_ERROR = 2, /* bus stuck, stretch timeout, ... */
} mitm_panel_status_t;

typedef enum {
    MITM_JOB_NONE = 0,
    MITM_JOB_READ,  /* read 2 bytes from the panel at 0x08 */
    MITM_JOB_WRITE, /* write the 5 bytes in job.data to the panel at 0x08 */
} mitm_job_type_t;

typedef struct {
    mitm_job_type_t type;
    uint8_t data[5]; /* WRITE: row (1-4), col (1-20), char, byte4, byte5 */
} mitm_job_t;

void mitm_init(mitm_platform_t platform, const char *name, uint16_t now_ms);

/* ---- bus R: we are the panel (slave 0x08), may be called from an ISR ---- */
void mitm_slave_write_begin(void);       /* address + W matched */
void mitm_slave_write_byte(uint8_t b);   /* one data byte (ACK it) */
void mitm_slave_read_begin(void);        /* address + R matched: hold SCL */
uint8_t mitm_slave_read_byte(void);      /* next byte to send (A, then B) */
void mitm_slave_stop(void);              /* STOP or repeated START */

/** the controller is waiting for an answer (SCL held) and it is not ready yet */
bool mitm_slave_read_waiting(void);

/* ---- bus P: we are the master towards the real panel ---- */
/** next transfer to do; reads first, then cells to forward */
bool mitm_panel_next_job(mitm_job_t *job);
void mitm_panel_write_done(mitm_panel_status_t status);
/** after this, mitm_slave_read_byte() returns the merged byte A */
void mitm_panel_read_done(mitm_panel_status_t status, uint8_t a, uint8_t b);

/* ---- UART to the host ---- */
void mitm_uart_rx(uint8_t byte);
/** next byte to send, or -1 if there is nothing */
int16_t mitm_uart_tx(void);

/* ---- time ---- */
void mitm_tick(uint16_t now_ms);

/* ---- for tests and diagnostics ---- */
uint8_t mitm_shadow_char(uint8_t row0, uint8_t col0);
uint8_t mitm_shadow_byte4(void);
uint8_t mitm_shadow_byte5(void);
mitm_panel_status_t mitm_panel_status(void);
