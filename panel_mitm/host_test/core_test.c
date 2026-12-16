/**
 * core_test.c - mitm_core on a PC against a simulated controller (bus R
 * master), a simulated PIC panel (bus P slave, original A/B rules) and a
 * simulated host on the UART.
 *
 *   gcc -std=c11 -Wall -Wextra -I../core core_test.c ../core/mitm_core.c ../core/slip.c -o core_test
 */
#include <stdio.h>
#include <string.h>

#include "mitm_core.h"
#include "slip.h"

static int fails;
static void check(const char *what, int ok) {
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

/* ---------------- simulated panel (PIC16C63A rules) ---------------- */
static struct {
    int present;
    uint8_t screen[4][20], b4, b5;
    uint8_t held, a, wheel_b; /* wheel_b: B bits 0-1 and 7 */
    int writes, reads;
} pnl;

static void panel_press(uint8_t mask) { pnl.a |= (uint8_t)(pnl.held ^ mask); pnl.held = mask; }

static mitm_panel_status_t panel_write(const uint8_t *d) {
    if (!pnl.present) return MITM_PANEL_NO_ANSWER;
    pnl.writes++;
    pnl.b4 = d[3];
    pnl.b5 = d[4];
    if (d[0] >= 1 && d[0] <= 4 && d[1] >= 1 && d[1] <= 20) pnl.screen[d[0] - 1][d[1] - 1] = d[2];
    return MITM_PANEL_OK;
}

static mitm_panel_status_t panel_read(uint8_t *a, uint8_t *b) {
    if (!pnl.present) return MITM_PANEL_NO_ANSWER;
    pnl.reads++;
    *a = pnl.a;
    *b = (uint8_t)(pnl.held | pnl.wheel_b);
    pnl.a = 0;
    pnl.wheel_b = 0;
    return MITM_PANEL_OK;
}

/* the main loop of a platform: carry out bus P jobs */
static void service_panel(void) {
    mitm_job_t job;
    while (mitm_panel_next_job(&job)) {
        if (job.type == MITM_JOB_READ) {
            uint8_t a = 0, b = 0;
            const mitm_panel_status_t s = panel_read(&a, &b);
            mitm_panel_read_done(s, a, b);
        } else {
            mitm_panel_write_done(panel_write(job.data));
        }
    }
}

/* ---------------- simulated host ---------------- */
typedef struct { uint8_t d[100]; int len; } frame_t;
static frame_t frames[400];
static int nframes, bad_crc;
static slip_decoder_t host_rx;

static uint8_t crc8(const uint8_t *p, int n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (uint8_t)((c & 0x80) ? (c << 1) ^ 0x07 : (c << 1));
    }
    return c;
}

/* read everything the MITM wants to send (max bytes, -1 = all) */
static void host_drain(int max) {
    int16_t c;
    while (max-- != 0 && (c = mitm_uart_tx()) >= 0) {
        if (slip_decoder_push(&host_rx, (uint8_t)c)) {
            const int len = (int)host_rx.len;
            if (crc8(host_rx.buf, len - 1) != host_rx.buf[len - 1]) { bad_crc++; continue; }
            frame_t *f = &frames[nframes++];
            f->len = len - 1;
            memcpy(f->d, host_rx.buf, (size_t)f->len);
        }
    }
}

static void host_clear(void) { nframes = 0; }

static void host_send_raw(const uint8_t *f, int len) {
    uint8_t enc[64];
    const size_t n = slip_encode(f, (size_t)len, enc);
    for (size_t i = 0; i < n; i++) mitm_uart_rx(enc[i]);
}

static void host_send(uint8_t cmd, const uint8_t *p, int plen) {
    uint8_t f[16];
    f[0] = cmd;
    memcpy(&f[1], p, (size_t)plen);
    f[1 + plen] = crc8(f, 1 + plen);
    host_send_raw(f, 2 + plen);
}

static int count(uint8_t cmd) {
    int n = 0;
    for (int i = 0; i < nframes; i++) n += frames[i].d[0] == cmd;
    return n;
}
static const frame_t *find(uint8_t cmd) {
    for (int i = 0; i < nframes; i++) if (frames[i].d[0] == cmd) return &frames[i];
    return NULL;
}
static const frame_t *find_last(uint8_t cmd) {
    for (int i = nframes - 1; i >= 0; i--) if (frames[i].d[0] == cmd) return &frames[i];
    return NULL;
}

/* ---------------- simulated controller (bus R master) ---------------- */
static void ctrl_write(uint8_t row, uint8_t col, uint8_t ch, uint8_t b4, uint8_t b5) {
    mitm_slave_write_begin();
    mitm_slave_write_byte(row);
    mitm_slave_write_byte(col);
    mitm_slave_write_byte(ch);
    mitm_slave_write_byte(b4);
    mitm_slave_write_byte(b5);
    mitm_slave_stop();
}

static void ctrl_read(uint8_t *a, uint8_t *b) {
    mitm_slave_read_begin();
    /* SCL is held until the main loop has read the panel */
    for (int i = 0; i < 3 && mitm_slave_read_waiting(); i++) service_panel();
    *a = mitm_slave_read_byte();
    *b = mitm_slave_read_byte();
    mitm_slave_stop();
}

static uint16_t t;
static void advance(uint16_t ms) { t = (uint16_t)(t + ms); mitm_tick(t); }

/* ---------------- tests ---------------- */
int main(void) {
    memset(&pnl, 0, sizeof pnl);
    memset(pnl.screen, ' ', sizeof pnl.screen);
    pnl.present = 1;
    slip_decoder_reset(&host_rx);
    mitm_init(MITM_PLATFORM_AVR, "panel_mitm test", 0);
    uint8_t a, b;

    printf("boot\n");
    host_drain(-1);
    check("hello at boot", find('h') && find('h')->d[1] == MITM_PROTO_VERSION && find('h')->d[2] == MITM_PLATFORM_AVR
                               && memcmp(&find('h')->d[3], "panel_mitm test", 15) == 0);
    check("panel status at boot = OK", find('P') && find('P')->d[1] == MITM_PANEL_OK);
    host_clear();

    printf("writes\n");
    ctrl_write(1, 1, 'R', 0x04, 0x00);
    ctrl_write(1, 2, 'E', 0x04, 0x00);
    service_panel();
    host_drain(-1);
    check("shadow holds the chars", mitm_shadow_char(0, 0) == 'R' && mitm_shadow_char(0, 1) == 'E');
    check("forwarded to the panel", pnl.screen[0][0] == 'R' && pnl.screen[0][1] == 'E' && pnl.b4 == 0x04);
    check("mirrored: C 1 1 R and C 1 2 E", count('C') == 2 && find('C')->d[1] == 1 && find('C')->d[2] == 1 && find('C')->d[3] == 'R');
    check("mirrored: L 04 00", find('L') && find('L')->d[1] == 0x04 && find('L')->d[2] == 0x00);
    check("no bad CRC", bad_crc == 0);
    host_clear();

    ctrl_write(1, 1, 'R', 0x04, 0x00); /* unchanged */
    service_panel();
    host_drain(-1);
    check("unchanged cell: forwarded to the panel, not mirrored", pnl.writes == 3 && nframes == 0);

    ctrl_write(1, 1, 'R', 0x04 | 0x02, 0x02); /* pump LED on, blinking */
    service_panel();
    host_drain(-1);
    check("LED change: L 06 02, panel gets it", find('L') && find('L')->d[1] == 0x06 && find('L')->d[2] == 0x02 && pnl.b4 == 0x06 && pnl.b5 == 0x02);
    host_clear();

    printf("write rules\n");
    mitm_slave_write_begin();
    mitm_slave_write_byte(2); mitm_slave_write_byte(5); mitm_slave_write_byte('X');
    mitm_slave_stop();
    check("fewer than 5 bytes: nothing applied", mitm_shadow_char(1, 4) == ' ');
    mitm_slave_write_begin();
    for (int i = 0; i < 7; i++) mitm_slave_write_byte((uint8_t[]){2, 5, 'Y', 0x06, 0x02, 9, 9}[i]);
    mitm_slave_stop();
    check("more than 5 bytes: first 5 applied", mitm_shadow_char(1, 4) == 'Y' && mitm_shadow_byte4() == 0x06);
    ctrl_write(9, 30, 'Z', 0x06, 0x02);
    check("invalid row/col: char ignored", mitm_shadow_char(0, 0) == 'R');
    service_panel();
    host_drain(-1);
    host_clear();

    printf("mirror coalesces when the UART is slow\n");
    for (int i = 0; i < 50; i++) ctrl_write(3, 7, (uint8_t)('0' + i % 10), 0x06, 0x02);
    service_panel();
    host_drain(-1);
    check("50 writes to one cell: one C frame with the last char", count('C') == 1 && find('C')->d[3] == '9');
    host_clear();

    printf("full screen\n");
    host_send('R', NULL, 0);
    host_drain(-1);
    {
        const frame_t *s = find('S');
        check("S: byte4, byte5 + 80 chars", s && s->len == 83 && s->d[1] == 0x06 && s->d[2] == 0x02);
        check("S: contents", s && s->d[3] == 'R' && s->d[4] == 'E' && s->d[3 + 20 + 4] == 'Y' && s->d[3 + 40 + 6] == '9');
    }
    host_clear();

    printf("reads, real panel\n");
    ctrl_read(&a, &b);
    check("idle read: 00 00", a == 0 && b == 0);
    panel_press(MITM_BTN_LEFT);
    ctrl_read(&a, &b);
    check("panel press: A 10 B 10", a == 0x10 && b == 0x10);
    panel_press(0);
    ctrl_read(&a, &b);
    check("panel release: A 10 B 00", a == 0x10 && b == 0x00);
    host_drain(-1);
    check("K frames for the non-zero panel reads", count('K') == 2 && find_last('K')->d[1] == 0x10 && find_last('K')->d[2] == 0x00);
    host_clear();

    printf("injection\n");
    host_send('B', (uint8_t[]){MITM_BTN_RIGHT}, 1);
    host_send('B', (uint8_t[]){0}, 1);
    ctrl_read(&a, &b);
    check("press + release between reads = click: A 04 B 00", a == 0x04 && b == 0x00);
    host_drain(-1);
    check("acks for B", count('a') == 2 && find('a')->d[1] == 'B' && find('a')->d[2] == 0);
    host_clear();

    host_send('B', (uint8_t[]){MITM_BTN_MIDDLE}, 1);
    ctrl_read(&a, &b);
    check("held: A 08 B 08", a == 0x08 && b == 0x08);
    ctrl_read(&a, &b);
    check("still held: A 00 B 08", a == 0x00 && b == 0x08);
    panel_press(MITM_BTN_POWER);
    ctrl_read(&a, &b);
    check("merged with the real panel: A 20 B 28", a == 0x20 && b == 0x28);
    panel_press(0);
    host_send('B', (uint8_t[]){0}, 1);
    ctrl_read(&a, &b);
    check("both released: A 28 B 00", a == 0x28 && b == 0x00);
    host_send('B', (uint8_t[]){0x41}, 1);
    host_drain(-1);
    check("bad mask rejected: a B 01", find_last('a') && find_last('a')->d[1] == 'B' && find_last('a')->d[2] == 1);
    host_clear();

    printf("hold timeout\n");
    host_send('B', (uint8_t[]){MITM_BTN_RIGHT}, 1);
    ctrl_read(&a, &b);
    advance(10000);
    ctrl_read(&a, &b);
    check("held at 10 s: B 04", b == 0x04);
    advance(5000);
    ctrl_read(&a, &b);
    check("released by the MITM after 15 s: A 04 B 00", a == 0x04 && b == 0x00);
    host_clear();

    printf("wheel\n");
    host_send('W', (uint8_t[]){5}, 1);
    ctrl_read(&a, &b);
    check("+5: first read 3 steps up (A 01 B 03)", a == 0x01 && b == 0x03);
    ctrl_read(&a, &b);
    check("+5: second read 2 steps up (A 01 B 02)", a == 0x01 && b == 0x02);
    ctrl_read(&a, &b);
    check("then nothing", a == 0 && b == 0);
    host_send('W', (uint8_t[]){(uint8_t)-2}, 1);
    ctrl_read(&a, &b);
    check("-2: A 01 B 82", a == 0x01 && b == 0x82);
    pnl.a = 0x01; pnl.wheel_b = 0x01; /* real wheel turned */
    host_send('W', (uint8_t[]){1}, 1);
    ctrl_read(&a, &b);
    check("real wheel wins the read", a == 0x01 && b == 0x01);
    ctrl_read(&a, &b);
    check("injected step goes out on the next read", a == 0x01 && b == 0x01);
    host_drain(-1);
    host_clear();

    printf("panel missing\n");
    pnl.present = 0;
    ctrl_write(4, 1, 'Q', 0x06, 0x02);
    service_panel();
    host_send('B', (uint8_t[]){MITM_BTN_LEFT}, 1);
    ctrl_read(&a, &b);
    check("controller still answered (injected only): A 10 B 10", a == 0x10 && b == 0x10);
    host_drain(-1);
    check("P 01 sent", find('P') && find('P')->d[1] == MITM_PANEL_NO_ANSWER && mitm_panel_status() == MITM_PANEL_NO_ANSWER);
    check("mirror still works", find('C') && find('C')->d[1] == 4 && find('C')->d[3] == 'Q');
    {
        mitm_job_t job;
        check("no writes while the panel is gone", !mitm_panel_next_job(&job));
    }
    host_send('B', (uint8_t[]){0}, 1);
    host_clear();

    memset(pnl.screen, ' ', sizeof pnl.screen); /* the panel restarted */
    pnl.present = 1;
    pnl.writes = 0;
    ctrl_read(&a, &b);
    service_panel();
    host_drain(-1);
    check("panel back: P 00", find('P') && find('P')->d[1] == MITM_PANEL_OK);
    check("panel back: whole screen sent again", pnl.writes == 80 && pnl.screen[0][0] == 'R' && pnl.screen[3][0] == 'Q' && pnl.b4 == 0x06);
    host_clear();

    printf("UART robustness\n");
    host_send_raw((const uint8_t[]){'B', MITM_BTN_LEFT, 0x00}, 3); /* wrong CRC */
    ctrl_read(&a, &b);
    check("frame with a bad CRC is ignored", a == 0 && b == 0);
    host_send('H', NULL, 0);
    host_drain(-1);
    check("H -> h and P", find('h') && find('P'));
    host_clear();

    printf("aborted read\n");
    mitm_slave_read_begin();
    mitm_slave_stop(); /* controller gave up */
    {
        mitm_job_t job;
        check("no panel read after an aborted read", !mitm_panel_next_job(&job) || job.type != MITM_JOB_READ);
    }

    printf("\n%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
