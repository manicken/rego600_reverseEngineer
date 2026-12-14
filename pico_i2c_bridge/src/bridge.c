#include "bridge.h"

#include <string.h>

#include "config.h"
#include "protocol.h"

typedef enum {
    BUS_IDLE,  // released, waiting for 'S'
    BUS_OPEN,  // START sent, SCL held low between bytes
    BUS_FAULT, // something went wrong; A/W/R fail until the next 'P' / 'S'
} bus_state_t;

static bb_i2c_t *g_bus;
static bridge_tx_fn g_tx;
static const char *g_name;
static bus_state_t g_state = BUS_IDLE;
static uint32_t g_last_cmd_ms;

static uint8_t to_status(bb_status_t s) {
    switch (s) {
        case BB_OK: return ST_ACK;
        case BB_NACK: return ST_NACK;
        case BB_STRETCH_TIMEOUT: return ST_SLAVE_TIMEOUT;
        default: return ST_BUS_ERROR;
    }
}

static void reply(uint8_t cmd, uint8_t seq, const uint8_t *payload, size_t n) {
    static uint8_t f[BRIDGE_MAX_REPLY];
    if (n > sizeof(f) - 2) n = sizeof(f) - 2;
    f[0] = (uint8_t)(cmd | REPLY_BIT);
    f[1] = seq;
    if (n) memcpy(&f[2], payload, n);
    g_tx(f, n + 2);
}

static void reply_status(uint8_t cmd, uint8_t seq, uint8_t status) {
    reply(cmd, seq, &status, 1);
}

void bridge_send_error(uint8_t code, const char *text) {
    uint8_t f[64];
    size_t n = 0;
    f[n++] = CMD_ERROR;
    f[n++] = 0;
    f[n++] = code;
    while (text && *text && n < sizeof(f)) f[n++] = (uint8_t)*text++;
    g_tx(f, n);
}

/** bring a faulted / open bus back to idle */
static void release_bus(void) {
    bb_status_t s = (g_state == BUS_OPEN) ? bb_stop(g_bus) : bb_recover(g_bus);
    if (s != BB_OK && !bb_bus_idle(g_bus)) s = bb_recover(g_bus);
    if (s != BB_OK) {
        g_state = BUS_FAULT;
        bridge_send_error(ERR_BUS_STUCK, "bus stuck, recovery failed");
    } else {
        g_state = BUS_IDLE;
    }
}

void bridge_init(bb_i2c_t *bus, bridge_tx_fn tx, const char *name) {
    g_bus = bus;
    g_tx = tx;
    g_name = name;
    g_state = BUS_IDLE;
    // the bus may be in any state after a reset of the Pico
    if (!bb_bus_idle(bus) && bb_recover(bus) != BB_OK) g_state = BUS_FAULT;
}

bool bridge_bus_open(void) {
    return g_state == BUS_OPEN;
}

static void do_start(void) {
    bb_status_t s;
    if (g_state == BUS_OPEN) {
        s = bb_start(g_bus, true);
    } else {
        if (g_state == BUS_FAULT || !bb_bus_idle(g_bus)) {
            if (bb_recover(g_bus) != BB_OK) { g_state = BUS_FAULT; return; }
        }
        s = bb_start(g_bus, false);
    }
    // the next 'A' reports the failure (bus error / slave timeout)
    g_state = (s == BB_OK) ? BUS_OPEN : BUS_FAULT;
}

/**
 * 'T': a whole transfer in one frame. A write sends START, SLA and the
 * data (stopping at the first NACK); a read sends START, SLA and clocks n
 * bytes. STOP at the end if requested, and always after a failure.
 */
static void do_transfer(uint8_t seq, const uint8_t *f, size_t n) {
    static uint8_t out[2 + BRIDGE_MAX_READ];
    if (n < 5) {
        uint8_t p[2] = {ST_BUS_ERROR, 0};
        reply(CMD_TRANS, seq, p, 2);
        return;
    }
    const uint8_t flags = f[2], sla = f[3];
    uint8_t rd_n = f[4];
    const uint8_t *data = &f[5];
    const size_t data_n = n - 5;
    const bool is_read = (sla & 1) != 0;
    if (rd_n > BRIDGE_MAX_READ) rd_n = BRIDGE_MAX_READ;

    uint8_t status = ST_ACK, failed_at = T_FAILED_NONE;
    size_t k = 2;

    if (!(flags & T_FLAG_NO_START)) {
        do_start();
        bb_status_t s = (g_state == BUS_OPEN) ? bb_write_byte(g_bus, sla) : BB_BUS_ERROR;
        if (s != BB_OK) {
            if (s != BB_NACK) g_state = BUS_FAULT;
            status = to_status(s);
            failed_at = 0;
        }
    } else if (g_state != BUS_OPEN) {
        status = ST_BUS_ERROR;
        failed_at = 0;
    }

    if (status == ST_ACK) {
        if (is_read) {
            for (uint8_t i = 0; i < rd_n; i++) {
                const bb_status_t s = bb_read_byte(g_bus, &out[k], i + 1 < rd_n);
                k++;
                if (s != BB_OK) {
                    g_state = BUS_FAULT;
                    status = to_status(s);
                    failed_at = (uint8_t)(i + 1);
                    break;
                }
            }
        } else {
            for (size_t i = 0; i < data_n; i++) {
                const bb_status_t s = bb_write_byte(g_bus, data[i]);
                if (s != BB_OK) {
                    if (s != BB_NACK) g_state = BUS_FAULT;
                    status = to_status(s);
                    failed_at = (uint8_t)(i + 1);
                    break;
                }
            }
        }
    }

    if ((flags & T_FLAG_STOP) || status != ST_ACK) {
        if (g_state != BUS_IDLE) release_bus();
    }

    if (is_read) while (k < (size_t)2 + rd_n) out[k++] = 0xFF; /* fill after a failure */
    out[0] = status;
    out[1] = failed_at;
    reply(CMD_TRANS, seq, out, k);
}

void bridge_handle_frame(const uint8_t *f, size_t n, uint32_t now_ms) {
    if (n < 2) {
        bridge_send_error(ERR_BAD_FRAME, "runt frame");
        return;
    }
    const uint8_t cmd = f[0], seq = f[1];
    const uint8_t arg = n > 2 ? f[2] : 0;
    g_last_cmd_ms = now_ms;

    switch (cmd) {
        case CMD_HELLO: {
            uint8_t p[48];
            size_t k = 0;
            p[k++] = ST_ACK;
            p[k++] = PROTO_VERSION;
            for (const char *s = g_name; *s && k < sizeof(p); s++) p[k++] = (uint8_t)*s;
            reply(cmd, seq, p, k);
            return;
        }

        case CMD_START:
            do_start();
            return;

        case CMD_ADDR:
        case CMD_WRITE: {
            if (g_state != BUS_OPEN) {
                reply_status(cmd, seq, ST_BUS_ERROR);
                return;
            }
            const bb_status_t s = bb_write_byte(g_bus, arg);
            // NACK is a normal answer, the bus stays ours; errors fault it
            if (s != BB_OK && s != BB_NACK) g_state = BUS_FAULT;
            reply_status(cmd, seq, to_status(s));
            return;
        }

        case CMD_READ: {
            uint8_t p[2] = {ST_BUS_ERROR, 0xFF};
            if (g_state == BUS_OPEN) {
                const bb_status_t s = bb_read_byte(g_bus, &p[1], arg != 0);
                if (s != BB_OK) g_state = BUS_FAULT;
                p[0] = to_status(s);
            }
            reply(cmd, seq, p, 2);
            return;
        }

        case CMD_STOP:
            if (g_state != BUS_IDLE) release_bus();
            return;

        case CMD_TRANS:
            do_transfer(seq, f, n);
            return;

        default:
            reply_status(cmd, seq, ST_UNKNOWN_CMD);
            return;
    }
}

void bridge_poll(uint32_t now_ms) {
    if (g_state == BUS_OPEN && (now_ms - g_last_cmd_ms) > BUS_HOLD_TIMEOUT_MS) {
        release_bus();
        // until the host sends 'S' again, its A/W/R fail with bus error
        if (g_state == BUS_IDLE) g_state = BUS_FAULT;
        bridge_send_error(ERR_BUS_HOLD_TIMEOUT, "bus left open by host, STOP sent");
    }
}

void bridge_host_gone(void) {
    if (g_state == BUS_OPEN) {
        release_bus();
        bridge_send_error(ERR_HOST_GONE, "host closed port, STOP sent");
    }
}
