/**
 * link_test.c - the direct link (bridge protocol over serial) on a PC.
 *
 *   gcc -std=c11 -Wall -I../src link_test.c ../src/bridge_link.c ../src/slip.c \
 *       ../src/panel_proto.c ../src/panel_io.c -o link_test
 */
#include <stdio.h>
#include <string.h>

#include "bridge_link.h"
#include "config.h"
#include "panel_io.h"
#include "panel_proto.h"
#include "slip.h"

static uint8_t rx[64];
static size_t rxlen;
static slip_decoder_t host_dec, dev_dec;
static uint8_t seq;

static void tx(const uint8_t *f, size_t n) { /* panel -> host, through SLIP */
    uint8_t enc[200];
    const size_t e = slip_encode(f, n, enc);
    for (size_t i = 0; i < e; i++)
        if (slip_decoder_push(&host_dec, enc[i])) { memcpy(rx, host_dec.buf, host_dec.len); rxlen = host_dec.len; }
}

static void send(const uint8_t *f, size_t n) { /* host -> panel, through SLIP */
    uint8_t enc[600];
    const size_t e = slip_encode(f, n, enc);
    rxlen = 0;
    for (size_t i = 0; i < e; i++)
        if (slip_decoder_push(&dev_dec, enc[i])) bridge_link_handle_frame(dev_dec.buf, dev_dec.len);
}
static void cmd(uint8_t c, int arg) {
    uint8_t f[3] = {c, ++seq, (uint8_t)arg};
    send(f, arg < 0 ? 2 : 3);
}
static void trans(uint8_t flags, uint8_t sla, uint8_t n, const uint8_t *d, size_t dn) {
    uint8_t f[300] = {'T', ++seq, flags, sla, n};
    if (dn) memcpy(&f[5], d, dn);
    send(f, 5 + dn);
}

static int fails;
static void expect(const char *name, const uint8_t *e, size_t n) {
    const int ok = rxlen == n && memcmp(rx, e, n) == 0;
    if (!ok) fails++;
    printf("%s %-36s got [", ok ? "  ok  " : "  FAIL", name);
    for (size_t i = 0; i < rxlen; i++) printf(" %02X", rx[i]);
    printf(" ]\n");
}
#define EXPECT(name, ...) do { uint8_t e_[] = {__VA_ARGS__}; expect(name, e_, sizeof e_); } while (0)
static void check(const char *name, int ok) { if (!ok) fails++; printf("%s %s\n", ok ? "  ok  " : "  FAIL", name); }

int main(void) {
    proto_init();
    panel_io_init();
    bridge_link_init(tx);

    cmd('H', -1);
    check("hello: 'h', ACK, v2, name", rxlen > 4 && rx[0] == 'h' && rx[2] == 0 && rx[3] == 2 && memcmp(&rx[4], "rego600", 7) == 0);

    /* raw: one character */
    cmd('S', 0);                      check("start: no reply", rxlen == 0);
    cmd('A', 0x08 << 1);              EXPECT("addr 0x08 W", 'a', seq, 0);
    const uint8_t chr[] = {2, 5, 'X', 0x44, 0x00};
    for (int i = 0; i < 5; i++) { cmd('W', chr[i]); }
    EXPECT("last W ack", 'w', seq, 0);
    cmd('P', -1);
    check("char landed at row 2 col 5", proto_chars[1][4] == 'X' && proto_dirty[1][4] && proto_byte4 == 0x44);

    cmd('S', 0); cmd('A', 0x50 << 1); EXPECT("other address: NACK", 'a', seq, 1);
    cmd('W', 1);                      EXPECT("write after NACK: NACK", 'w', seq, 1);
    cmd('P', -1);
    cmd('A', 0x08 << 1);              EXPECT("addr without START: bus error", 'a', seq, 2);
    cmd('R', 1);                      EXPECT("read without START: bus error", 'r', seq, 2, 0xFF);

    /* raw read: buttons */
    panel_io_buttons(BTN_LEFT, 0);
    cmd('S', 0); cmd('A', (0x08 << 1) | 1); EXPECT("addr 0x08 R", 'a', seq, 0);
    cmd('R', 1);                      EXPECT("read A = 0x10", 'r', seq, 0, 0x10);
    cmd('R', 0);                      EXPECT("read B = 0x10", 'r', seq, 0, 0x10);
    cmd('P', -1);
    panel_io_buttons(0, 10);

    /* buffered: T write + T prefetch read */
    { const uint8_t d[] = {4, 20, 'Z', 0x40, 0x00};
      trans(1, 0x08 << 1, 0, d, 5);   EXPECT("T write", 't', seq, 0, 0xFF); }
    check("T char landed at row 4 col 20", proto_chars[3][19] == 'Z');
    panel_io_buttons(BTN_WHEEL_LEFT, 100);
    trans(1, (0x08 << 1) | 1, 2, 0, 0); EXPECT("T read 2: wheel left", 't', seq, 0, 0xFF, 0x01, 0x81);
    { const uint8_t d[] = {1};
      trans(1, 0x33 << 1, 0, d, 1);   EXPECT("T other address", 't', seq, 1, 0); }
    { const uint8_t d[] = {1};
      trans(1 | 2, 0, 0, d, 1);       EXPECT("T NO_START, bus idle", 't', seq, 2, 0); }
    /* chunked: first chunk keeps the bus open, continuation without START */
    { const uint8_t a[] = {3, 1, 'C'}, b[] = {0x40, 0x00};
      trans(0, 0x08 << 1, 0, a, 3);   EXPECT("chunk 1", 't', seq, 0, 0xFF);
      trans(1 | 2, 0, 0, b, 2);       EXPECT("chunk 2", 't', seq, 0, 0xFF); }
    check("chunked char landed", proto_chars[2][0] == 'C');

    cmd('Z', -1);                     EXPECT("unknown command", 'z', seq, 0xFE);
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
