#include "panel_io.h"

#include <stdbool.h>

#include "config.h"
#include "panel_proto.h"

typedef struct {
    uint8_t mask;
    int8_t dir;
    bool down;
    uint16_t next_ms; /* next auto-repeat step */
} wheel_button_t;

static wheel_button_t wheel[2] = {
    {BTN_WHEEL_RIGHT, +1, false, 0},
    {BTN_WHEEL_LEFT, -1, false, 0},
};

/* blink phase: free running from power-up like the original PIC panel
   (TMR0 ISR toggles a flag every second), starting in the off phase */
static bool blink_started;
static bool blink_on_phase;
static uint16_t blink_phase_start;

void panel_io_init(void) {
    for (uint8_t i = 0; i < 2; i++) wheel[i].down = false;
    blink_started = false;
}

void panel_io_buttons(uint8_t raw, uint16_t now) {
#if BUTTON_ACTIVE_LOW
    raw = (uint8_t)~raw;
#endif
    proto_set_buttons(raw & BTN_PANEL_MASK);

    for (uint8_t i = 0; i < 2; i++) {
        wheel_button_t *w = &wheel[i];
        const bool pressed = (raw & w->mask) != 0;
        if (pressed && !w->down) {
            proto_wheel_step(w->dir);
            w->next_ms = (uint16_t)(now + WHEEL_REPEAT_DELAY_MS);
        } else if (pressed && (int16_t)(now - w->next_ms) >= 0) {
            proto_wheel_step(w->dir);
            w->next_ms = (uint16_t)(w->next_ms + WHEEL_REPEAT_RATE_MS);
        }
        w->down = pressed;
    }
}

uint8_t panel_io_leds(uint16_t now) {
    if (!blink_started) {
        blink_started = true;
        blink_on_phase = false;
        blink_phase_start = now;
    }
    /* step by whole half periods: no drift and no glitch when the 16-bit
       millisecond counter wraps */
    while ((uint16_t)(now - blink_phase_start) >= BLINK_HALF_PERIOD_MS) {
        blink_phase_start = (uint16_t)(blink_phase_start + BLINK_HALF_PERIOD_MS);
        blink_on_phase = !blink_on_phase;
    }

    /* before the first write from the master: just the backlight */
    if (!proto_got_data) return LED_BACKLIGHT;

    /* same as the PIC: steady = byte4 & ~byte5, blinking = byte4 & byte5 & phase */
    const uint8_t on = proto_byte4 & LED_OUTPUT_MASK;
    const uint8_t blink = blink_on_phase ? 0 : (proto_byte5 & LED_OUTPUT_MASK);
    uint8_t out = (uint8_t)(on & ~blink);
    /* REGO: byte4 bit 0x40 = backlight OFF. It is set 30 min after the last
       button/wheel activity (timer 0x1B58, flag 0x0A1C, built at 0x7E81).
       Q6 drives the MOSFET, high = light on, so invert it. */
    out ^= LED_BACKLIGHT;
    return out;
}
