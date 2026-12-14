#include "slip.h"

void slip_decoder_reset(slip_decoder_t *d) {
    d->len = 0;
    d->esc = false;
    d->overflow = false;
    d->done = false;
}

bool slip_decoder_push(slip_decoder_t *d, uint8_t b) {
    if (d->done) slip_decoder_reset(d); // previous frame was consumed

    if (b == SLIP_END) {
        const bool complete = d->len > 0 && !d->overflow;
        if (complete) d->done = true; // keep buf/len for the caller
        else slip_decoder_reset(d);
        return complete;
    }
    if (d->esc) {
        d->esc = false;
        if (b == SLIP_ESC_END) b = SLIP_END;
        else if (b == SLIP_ESC_ESC) b = SLIP_ESC;
        // invalid escape: keep the byte as-is
    } else if (b == SLIP_ESC) {
        d->esc = true;
        return false;
    }
    if (d->len >= SLIP_MAX_FRAME) {
        d->overflow = true;
        return false;
    }
    d->buf[d->len++] = b;
    return false;
}

size_t slip_encode(const uint8_t *frame, size_t len, uint8_t *out) {
    size_t n = 0;
    out[n++] = SLIP_END;
    for (size_t i = 0; i < len; i++) {
        const uint8_t b = frame[i];
        if (b == SLIP_END) { out[n++] = SLIP_ESC; out[n++] = SLIP_ESC_END; }
        else if (b == SLIP_ESC) { out[n++] = SLIP_ESC; out[n++] = SLIP_ESC_ESC; }
        else out[n++] = b;
    }
    out[n++] = SLIP_END;
    return n;
}
