#include "bridge_link.h"

#include <stdbool.h>

#include "config.h"
#include "panel_proto.h"

/* protocol constants (same values as pico_i2c_bridge/src/protocol.h) */
#define PROTO_VERSION 2
#define CMD_HELLO 'H'
#define CMD_START 'S'
#define CMD_ADDR 'A'
#define CMD_WRITE 'W'
#define CMD_READ 'R'
#define CMD_STOP 'P'
#define CMD_TRANS 'T'
#define REPLY_BIT 0x20
#define T_FLAG_STOP 0x01
#define T_FLAG_NO_START 0x02
#define T_FAILED_NONE 0xFF
#define ST_ACK 0x00
#define ST_NACK 0x01
#define ST_BUS_ERROR 0x02
#define ST_UNKNOWN_CMD 0xFE

#define LINK_NAME "rego600 avr panel (direct link)"
#define LINK_MAX_READ 32 /* the panel answers 2 bytes; more is padding */

typedef enum { TARGET_NONE, TARGET_WRITE, TARGET_READ } target_t;

static bridge_link_tx_fn g_tx;
static bool bus_open;        /* START seen, no STOP */
static target_t target;      /* what the addressed transfer is */
static bool first_read;      /* next read is byte A (takes the snapshot) */

void bridge_link_init(bridge_link_tx_fn tx) {
    g_tx = tx;
    bus_open = false;
    target = TARGET_NONE;
}

static void reply(uint8_t cmd, const uint8_t *frame_seq, const uint8_t *p, uint8_t n) {
    uint8_t f[4 + LINK_MAX_READ];
    f[0] = (uint8_t)(cmd | REPLY_BIT);
    f[1] = *frame_seq;
    for (uint8_t i = 0; i < n; i++) f[2 + i] = p[i];
    g_tx(f, (size_t)n + 2);
}

/** the address phase on the virtual bus; returns ACK / NACK / BUS_ERROR */
static uint8_t address(uint8_t sla) {
    if (!bus_open) return ST_BUS_ERROR;
    if ((sla >> 1) != PANEL_I2C_ADDR) {
        target = TARGET_NONE; /* nobody else on this bus */
        return ST_NACK;
    }
    if (sla & 1) {
        target = TARGET_READ;
        first_read = true;
    } else {
        target = TARGET_WRITE;
        proto_rx_start();
    }
    return ST_ACK;
}

static uint8_t write_byte(uint8_t b) {
    if (!bus_open) return ST_BUS_ERROR;
    if (target != TARGET_WRITE) return ST_NACK;
    proto_rx_byte(b);
    return ST_ACK;
}

static uint8_t read_byte(void) {
    if (target != TARGET_READ) return 0xFF; /* nobody drives SDA */
    const uint8_t v = first_read ? proto_tx_start() : proto_tx_next();
    first_read = false;
    return v;
}

static void stop(void) {
    bus_open = false;
    target = TARGET_NONE;
}

static void transfer(const uint8_t *f, size_t n) {
    uint8_t out[2 + LINK_MAX_READ];
    uint8_t k = 2;
    if (n < 5) {
        out[0] = ST_BUS_ERROR;
        out[1] = 0;
        reply(CMD_TRANS, &f[1], out, 2);
        return;
    }
    const uint8_t flags = f[2], sla = f[3];
    uint8_t rd_n = f[4];
    if (rd_n > LINK_MAX_READ) rd_n = LINK_MAX_READ;
    const bool is_read = (sla & 1) != 0;

    uint8_t status = ST_ACK, failed_at = T_FAILED_NONE;
    if (!(flags & T_FLAG_NO_START)) {
        bus_open = true;
        status = address(sla);
        if (status != ST_ACK) failed_at = 0;
    } else if (!bus_open) {
        status = ST_BUS_ERROR;
        failed_at = 0;
    }

    if (status == ST_ACK) {
        if (is_read) {
            for (uint8_t i = 0; i < rd_n; i++) out[k++] = read_byte();
        } else {
            for (size_t i = 5; i < n; i++) write_byte(f[i]);
        }
    }
    if ((flags & T_FLAG_STOP) || status != ST_ACK) stop();
    if (is_read) while (k < 2 + rd_n) out[k++] = 0xFF;

    out[0] = status;
    out[1] = failed_at;
    reply(CMD_TRANS, &f[1], out, k);
}

void bridge_link_handle_frame(const uint8_t *f, size_t n) {
    if (n < 2) return;
    const uint8_t cmd = f[0];
    const uint8_t arg = n > 2 ? f[2] : 0;
    uint8_t p[2 + sizeof(LINK_NAME)];

    switch (cmd) {
        case CMD_HELLO: {
            uint8_t k = 0;
            p[k++] = ST_ACK;
            p[k++] = PROTO_VERSION;
            for (const char *s = LINK_NAME; *s; s++) p[k++] = (uint8_t)*s;
            reply(cmd, &f[1], p, k);
            return;
        }
        case CMD_START:
            bus_open = true;
            target = TARGET_NONE;
            return;
        case CMD_ADDR:
            p[0] = address(arg);
            reply(cmd, &f[1], p, 1);
            return;
        case CMD_WRITE:
            p[0] = write_byte(arg);
            reply(cmd, &f[1], p, 1);
            return;
        case CMD_READ:
            p[0] = bus_open ? ST_ACK : ST_BUS_ERROR;
            p[1] = bus_open ? read_byte() : 0xFF;
            reply(cmd, &f[1], p, 2);
            return;
        case CMD_STOP:
            stop();
            return;
        case CMD_TRANS:
            transfer(f, n);
            return;
        default:
            p[0] = ST_UNKNOWN_CMD;
            reply(cmd, &f[1], p, 1);
            return;
    }
}
