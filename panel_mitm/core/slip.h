/**
 * slip.h - SLIP framing (RFC 1055). Same code as avr_front_panel/src/slip.h, pico_i2c_bridge/src/slip.h
 * and utils/slip.js in the simulator - keep them in step.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SLIP_END 0xC0
#define SLIP_ESC 0xDB
#define SLIP_ESC_END 0xDC
#define SLIP_ESC_ESC 0xDD

#ifndef SLIP_MAX_FRAME
#define SLIP_MAX_FRAME 256
#endif

typedef struct {
    uint8_t buf[SLIP_MAX_FRAME];
    size_t len;
    bool esc;
    bool overflow;
    bool done;     // buf holds a delivered frame; cleared by the next push
} slip_decoder_t;

void slip_decoder_reset(slip_decoder_t *d);

/**
 * feed one byte; returns true when d->buf / d->len hold a complete frame,
 * valid until the next push
 */
bool slip_decoder_push(slip_decoder_t *d, uint8_t byte);

/**
 * encode a frame as END ... END into out (worst case 2 * len + 2 bytes);
 * returns the encoded length
 */
size_t slip_encode(const uint8_t *frame, size_t len, uint8_t *out);
