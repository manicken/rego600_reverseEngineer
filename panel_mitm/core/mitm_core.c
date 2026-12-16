#include "mitm_core.h"

#include <string.h>

#include "slip.h"

/* ---- interrupt locking: the slave side may run in an ISR ---- */
#if defined(__AVR__)
#include <avr/interrupt.h>
#include <avr/io.h>
#define MITM_CRITICAL_BEGIN { const uint8_t _sreg = SREG; cli();
#define MITM_CRITICAL_END SREG = _sreg; }
#elif defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "hardware/sync.h"
#define MITM_CRITICAL_BEGIN { const uint32_t _irq = save_and_disable_interrupts();
#define MITM_CRITICAL_END restore_interrupts(_irq); }
#else
#define MITM_CRITICAL_BEGIN {
#define MITM_CRITICAL_END }
#endif

#define CELLS (MITM_ROWS * MITM_COLS)
#define DIRTY_BYTES ((CELLS + 7) / 8)
#define NAME_MAX 24
#define WHEEL_LIMIT 1000

static mitm_platform_t platform;
static char name[NAME_MAX + 1];
static uint16_t now;

/* ---------------- shadow (written by the slave side) ---------------- */
static volatile uint8_t chars[CELLS];
static volatile uint8_t byte4, byte5;
static volatile uint8_t panel_dirty[DIRTY_BYTES]; /* cells to forward to the panel */
static volatile uint8_t uart_dirty[DIRTY_BYTES];  /* cells to mirror to the host */
static volatile bool panel_led_dirty, uart_led_dirty;
static volatile uint8_t last_cell = 0xFF; /* last written cell, carries LED-only changes */

static inline void dirty_set(volatile uint8_t *map, uint8_t i) { map[i >> 3] |= (uint8_t)(1u << (i & 7)); }
static inline bool dirty_take(volatile uint8_t *map, uint8_t i) {
    const uint8_t m = (uint8_t)(1u << (i & 7));
    if (!(map[i >> 3] & m)) return false;
    map[i >> 3] &= (uint8_t)~m;
    return true;
}

/* ---------------- bus R slave state ---------------- */
static volatile uint8_t rx[5];
static volatile uint8_t rx_idx = 5; /* 5 = not in a write */
static volatile bool read_pending; /* address + R seen, answer not ready */
static volatile bool read_ready;
static volatile uint8_t tx[2];
static volatile uint8_t tx_idx;

/* ---------------- bus P ---------------- */
static mitm_panel_status_t panel_status;
static bool resync; /* the panel failed: send it everything once it answers again */
static uint8_t panel_scan;

/* ---------------- injection (main loop only) ---------------- */
static uint8_t held;    /* buttons the host holds */
static uint8_t changed; /* bits changed since the last controller read */
static int16_t wheel;   /* queued wheel steps, + = increase */
static uint16_t held_at; /* last B command */

/* ---------------- UART ---------------- */
static slip_decoder_t rx_slip;
static uint8_t frame[1 + 2 + CELLS + 1];  /* largest: S */
static uint8_t txbuf[2 * sizeof(frame) + 2];
static uint16_t tx_len, tx_pos;
static bool send_hello, send_status, send_screen;
static uint8_t uart_scan;

#define QLEN 4
static uint8_t ack_q[QLEN][2], ack_n;
static uint8_t key_q[QLEN][2], key_n;

static uint8_t crc8(const uint8_t *p, uint16_t n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (uint8_t i = 0; i < 8; i++) c = (uint8_t)((c & 0x80) ? (c << 1) ^ 0x07 : (c << 1));
    }
    return c;
}

static void q_push(uint8_t q[QLEN][2], uint8_t *n, uint8_t x, uint8_t y) {
    if (*n == QLEN) { /* full: drop the oldest */
        memmove(q[0], q[1], (QLEN - 1) * 2);
        (*n)--;
    }
    q[*n][0] = x;
    q[*n][1] = y;
    (*n)++;
}

static void q_pop(uint8_t q[QLEN][2], uint8_t *n) {
    memmove(q[0], q[1], (QLEN - 1) * 2);
    (*n)--;
}

static void set_panel_status(mitm_panel_status_t s) {
    if (s != panel_status) {
        panel_status = s;
        send_status = true;
    }
}

/* ======================= init ======================= */

void mitm_init(mitm_platform_t plat, const char *n, uint16_t t) {
    platform = plat;
    strncpy(name, n ? n : "", NAME_MAX);
    name[NAME_MAX] = 0;
    now = t;

    for (uint8_t i = 0; i < CELLS; i++) chars[i] = ' ';
    byte4 = byte5 = 0;
    memset((void *)panel_dirty, 0, sizeof panel_dirty);
    memset((void *)uart_dirty, 0, sizeof uart_dirty);
    panel_led_dirty = uart_led_dirty = false;
    last_cell = 0xFF;

    rx_idx = 5;
    read_pending = read_ready = false;
    tx_idx = 2;

    panel_status = MITM_PANEL_OK;
    resync = false;
    panel_scan = 0;

    held = changed = 0;
    wheel = 0;
    held_at = t;

    slip_decoder_reset(&rx_slip);
    tx_len = tx_pos = 0;
    ack_n = key_n = 0;
    uart_scan = 0;
    send_hello = send_status = true; /* announce ourselves at boot */
    send_screen = false;
}

/* ======================= bus R (slave) ======================= */

/* the 5th byte: same rules as the panel - byte4/5 always, the char only
   for a valid row/column */
static void apply_write(void) {
    const uint8_t row = rx[0], col = rx[1], ch = rx[2], b4 = rx[3], b5 = rx[4];
    if (b4 != byte4 || b5 != byte5) {
        byte4 = b4;
        byte5 = b5;
        uart_led_dirty = true;
        panel_led_dirty = true;
    }
    if (row >= 1 && row <= MITM_ROWS && col >= 1 && col <= MITM_COLS) {
        const uint8_t i = (uint8_t)((row - 1) * MITM_COLS + (col - 1));
        if (chars[i] != ch) {
            chars[i] = ch;
            dirty_set(uart_dirty, i);
        }
        /* always forwarded, even unchanged: like the controller talking to
           the panel directly, a panel that reset itself gets healed */
        dirty_set(panel_dirty, i);
        last_cell = i;
    }
}

void mitm_slave_write_begin(void) {
    rx_idx = 0;
}

void mitm_slave_write_byte(uint8_t b) {
    if (rx_idx >= 5) return; /* extra bytes (or no write open): ignored */
    rx[rx_idx++] = b;
    if (rx_idx == 5) apply_write();
}

void mitm_slave_read_begin(void) {
    rx_idx = 5;
    tx_idx = 0;
    read_ready = false;
    read_pending = true;
}

uint8_t mitm_slave_read_byte(void) {
    if (!read_ready || tx_idx >= 2) return 0x00;
    return tx[tx_idx++];
}

void mitm_slave_stop(void) {
    rx_idx = 5;
    read_pending = false; /* an aborted read is not answered later */
}

bool mitm_slave_read_waiting(void) {
    return read_pending && !read_ready;
}

/* ======================= bus P (master) ======================= */

static void fill_cell_job(mitm_job_t *job, uint8_t i) {
    job->type = MITM_JOB_WRITE;
    job->data[0] = (uint8_t)(i / MITM_COLS + 1);
    job->data[1] = (uint8_t)(i % MITM_COLS + 1);
    job->data[2] = chars[i];
    job->data[3] = byte4;
    job->data[4] = byte5;
    panel_led_dirty = false; /* byte4/5 ride along with every cell */
}

bool mitm_panel_next_job(mitm_job_t *job) {
    job->type = MITM_JOB_NONE;

    /* the controller is stretched on a read: that always comes first */
    if (read_pending && !read_ready) {
        job->type = MITM_JOB_READ;
        return true;
    }
    /* a panel that does not answer is only probed by the controller's
       reads; everything is sent again once it is back (resync) */
    if (panel_status != MITM_PANEL_OK) return false;

    bool found = false;
    MITM_CRITICAL_BEGIN
    for (uint8_t n = 0; n < CELLS && !found; n++) {
        const uint8_t i = panel_scan;
        if (++panel_scan == CELLS) panel_scan = 0;
        if (dirty_take(panel_dirty, i)) {
            fill_cell_job(job, i);
            found = true;
        }
    }
    if (!found && panel_led_dirty && last_cell != 0xFF) {
        fill_cell_job(job, last_cell); /* LED-only change */
        found = true;
    }
    MITM_CRITICAL_END
    return found;
}

void mitm_panel_write_done(mitm_panel_status_t status) {
    if (status != MITM_PANEL_OK) {
        set_panel_status(status);
        resync = true;
    }
}

void mitm_panel_read_done(mitm_panel_status_t status, uint8_t a, uint8_t b) {
    if (status == MITM_PANEL_OK) {
        set_panel_status(MITM_PANEL_OK);
        if (resync) {
            resync = false;
            MITM_CRITICAL_BEGIN
            for (uint8_t i = 0; i < CELLS; i++) dirty_set(panel_dirty, i);
            MITM_CRITICAL_END
        }
        if (a | b) q_push(key_q, &key_n, a, b);
    } else {
        set_panel_status(status);
        resync = true;
        a = b = 0;
    }

    /* injected state, same rules as the panel: A = changed bits since the
       last read, B = held now; wheel: up to 3 steps per read */
    a |= changed & MITM_BTN_MASK;
    b |= held & MITM_BTN_MASK;
    changed = 0;
    if (!(a & 0x01) && wheel != 0) {
        const int16_t mag = wheel < 0 ? -wheel : wheel;
        const uint8_t n = (uint8_t)(mag > 3 ? 3 : mag);
        b |= n;
        if (wheel < 0) b |= 0x80;
        a |= 0x01;
        wheel = (int16_t)(wheel < 0 ? wheel + n : wheel - n);
    }

    MITM_CRITICAL_BEGIN
    if (read_pending) { /* not aborted by a STOP meanwhile */
        tx[0] = a;
        tx[1] = b;
        tx_idx = 0;
        read_ready = true;
        read_pending = false;
    }
    MITM_CRITICAL_END
}

/* ======================= UART ======================= */

static void handle_frame(const uint8_t *f, uint16_t len) {
    if (len < 2 || crc8(f, (uint16_t)(len - 1)) != f[len - 1]) return; /* bad CRC: dropped */
    const uint8_t cmd = f[0];
    const uint16_t plen = (uint16_t)(len - 2);
    const uint8_t *p = f + 1;

    switch (cmd) {
    case 'H':
        send_hello = send_status = true;
        break;
    case 'R':
        send_screen = true;
        break;
    case 'B':
        if (plen != 1 || (p[0] & (uint8_t)~MITM_BTN_MASK)) {
            q_push(ack_q, &ack_n, 'B', 1);
            break;
        }
        changed |= (uint8_t)(held ^ p[0]);
        held = p[0];
        held_at = now;
        q_push(ack_q, &ack_n, 'B', 0);
        break;
    case 'W':
        if (plen != 1) {
            q_push(ack_q, &ack_n, 'W', 1);
            break;
        }
        wheel = (int16_t)(wheel + (int8_t)p[0]);
        if (wheel > WHEEL_LIMIT) wheel = WHEEL_LIMIT;
        if (wheel < -WHEEL_LIMIT) wheel = -WHEEL_LIMIT;
        q_push(ack_q, &ack_n, 'W', 0);
        break;
    default:
        break; /* unknown: ignored */
    }
}

void mitm_uart_rx(uint8_t byte) {
    if (slip_decoder_push(&rx_slip, byte)) handle_frame(rx_slip.buf, (uint16_t)rx_slip.len);
}

/* builds the next frame into frame[], returns its length without CRC (0 = none) */
static uint16_t build_frame(void) {
    uint16_t n = 0;
    if (send_hello) {
        send_hello = false;
        frame[n++] = 'h';
        frame[n++] = MITM_PROTO_VERSION;
        frame[n++] = (uint8_t)platform;
        for (const char *s = name; *s; s++) frame[n++] = (uint8_t)*s;
        return n;
    }
    if (send_status) {
        send_status = false;
        frame[n++] = 'P';
        frame[n++] = (uint8_t)panel_status;
        return n;
    }
    if (ack_n) {
        frame[n++] = 'a';
        frame[n++] = ack_q[0][0];
        frame[n++] = ack_q[0][1];
        q_pop(ack_q, &ack_n);
        return n;
    }
    if (key_n) {
        frame[n++] = 'K';
        frame[n++] = key_q[0][0];
        frame[n++] = key_q[0][1];
        q_pop(key_q, &key_n);
        return n;
    }
    if (send_screen) {
        send_screen = false;
        frame[n++] = 'S';
        MITM_CRITICAL_BEGIN
        frame[n++] = byte4;
        frame[n++] = byte5;
        for (uint8_t i = 0; i < CELLS; i++) frame[n++] = chars[i];
        /* the host now has everything */
        memset((void *)uart_dirty, 0, sizeof uart_dirty);
        uart_led_dirty = false;
        MITM_CRITICAL_END
        return n;
    }
    MITM_CRITICAL_BEGIN
    if (uart_led_dirty) {
        uart_led_dirty = false;
        frame[n++] = 'L';
        frame[n++] = byte4;
        frame[n++] = byte5;
    } else {
        for (uint8_t k = 0; k < CELLS && !n; k++) {
            const uint8_t i = uart_scan;
            if (++uart_scan == CELLS) uart_scan = 0;
            if (dirty_take(uart_dirty, i)) {
                frame[n++] = 'C';
                frame[n++] = (uint8_t)(i / MITM_COLS + 1);
                frame[n++] = (uint8_t)(i % MITM_COLS + 1);
                frame[n++] = chars[i];
            }
        }
    }
    MITM_CRITICAL_END
    return n;
}

int16_t mitm_uart_tx(void) {
    if (tx_pos >= tx_len) {
        const uint16_t n = build_frame();
        if (!n) return -1;
        frame[n] = crc8(frame, n);
        tx_len = (uint16_t)slip_encode(frame, (size_t)n + 1, txbuf);
        tx_pos = 0;
    }
    return txbuf[tx_pos++];
}

/* ======================= time ======================= */

void mitm_tick(uint16_t t) {
    now = t;
    if (held && (uint16_t)(now - held_at) >= MITM_HOLD_TIMEOUT_MS) {
        changed |= held; /* reads as a release */
        held = 0;
    }
}

/* ======================= diagnostics ======================= */

uint8_t mitm_shadow_char(uint8_t row0, uint8_t col0) { return chars[row0 * MITM_COLS + col0]; }
uint8_t mitm_shadow_byte4(void) { return byte4; }
uint8_t mitm_shadow_byte5(void) { return byte5; }
mitm_panel_status_t mitm_panel_status(void) { return panel_status; }
