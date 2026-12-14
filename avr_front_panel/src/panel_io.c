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

void panel_io_init(void) {
    for (uint8_t i = 0; i < 2; i++) wheel[i].down = false;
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
    /* before the first write from the master: just the backlight */
    if (!proto_got_data) return LED_BACKLIGHT;

    const uint8_t on = proto_byte4 & LED_OUTPUT_MASK;
    const bool blink_off_phase = ((now / BLINK_HALF_PERIOD_MS) & 1) != 0;
    const uint8_t blink = blink_off_phase ? (proto_byte5 & LED_OUTPUT_MASK) : 0;
    return (uint8_t)(on & ~blink);
}
