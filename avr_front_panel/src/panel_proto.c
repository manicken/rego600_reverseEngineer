#include "panel_proto.h"

#include "port.h"

volatile uint8_t proto_chars[TEXT_ROWS][TEXT_COLS];
volatile uint8_t proto_dirty[TEXT_ROWS][TEXT_COLS];
volatile uint8_t proto_byte4;
volatile uint8_t proto_byte5;
volatile bool proto_got_data;

static volatile uint8_t held;        /* buttons held now */
static volatile uint8_t latched_a;   /* presses not yet reported */
static volatile int8_t wheel_pending;

static uint8_t rx[5];
static uint8_t rx_idx;
static uint8_t tx[2];
static uint8_t tx_idx;

void proto_clear(void) {
    for (uint8_t r = 0; r < TEXT_ROWS; r++)
        for (uint8_t c = 0; c < TEXT_COLS; c++) {
            proto_chars[r][c] = ' ';
            proto_dirty[r][c] = 1;
        }
}

void proto_init(void) {
    proto_clear();
    proto_byte4 = 0;
    proto_byte5 = 0;
    proto_got_data = false;
    held = latched_a = 0;
    wheel_pending = 0;
    rx_idx = tx_idx = 0;
}

void proto_put_string(uint8_t row, uint8_t col, const char *s) {
    while (*s && row < TEXT_ROWS && col < TEXT_COLS) {
        proto_chars[row][col] = (uint8_t)*s++;
        proto_dirty[row][col] = 1;
        col++;
    }
}

/* ---------------- ISR side ---------------- */

void proto_rx_start(void) {
    rx_idx = 0;
}

static void commit(void) {
    if (!proto_got_data) {
        proto_got_data = true;
        proto_clear(); /* drop the splash screen */
    }
    const uint8_t row = rx[0], col = rx[1];
    if (row >= 1 && row <= TEXT_ROWS && col >= 1 && col <= TEXT_COLS) {
        proto_chars[row - 1][col - 1] = rx[2];
        proto_dirty[row - 1][col - 1] = 1;
    }
    proto_byte4 = rx[3];
    proto_byte5 = rx[4];
}

void proto_rx_byte(uint8_t b) {
    if (rx_idx < sizeof(rx)) {
        rx[rx_idx] = b;
        /* applied at the 5th byte, without waiting for STOP (like the simulator) */
        if (rx_idx == sizeof(rx) - 1) commit();
        rx_idx++;
    }
}

uint8_t proto_tx_start(void) {
    if (wheel_pending != 0) {
        const int8_t dir = wheel_pending > 0 ? 1 : -1;
        wheel_pending -= dir;
        tx[0] = 0x01;
        tx[1] = (uint8_t)(0x01 | (dir < 0 ? 0x80 : 0x00));
    } else {
        const uint8_t a = latched_a, b = held;
        tx[0] = a;
        tx[1] = b;
        if ((a & BTN_PANEL_MASK) != (b & BTN_PANEL_MASK)) latched_a = 0;
    }
    tx_idx = 1;
    return tx[0];
}

uint8_t proto_tx_next(void) {
    return tx_idx < sizeof(tx) ? tx[tx_idx++] : 0x00;
}

/* ---------------- main-loop side ---------------- */

void proto_set_buttons(uint8_t now) {
    now &= BTN_PANEL_MASK;
    CRITICAL_BEGIN
    latched_a |= (uint8_t)(now & ~held); /* new presses */
    held = now;
    CRITICAL_END
}

void proto_wheel_step(int8_t dir) {
    CRITICAL_BEGIN
    if (dir > 0 && wheel_pending < WHEEL_MAX_PENDING) wheel_pending++;
    else if (dir < 0 && wheel_pending > -WHEEL_MAX_PENDING) wheel_pending--;
    CRITICAL_END
}
