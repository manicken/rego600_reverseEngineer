/**
 * bridge_link.h - "direct link" mode: the panel speaks the I2C bridge
 * protocol (v2, see pico_i2c_bridge/src/protocol.h and
 * 80c552-sim/80c552/i2c_bridge.js) itself, over its serial port.
 *
 * The simulator connects to the Nano's USB serial port as if it were the
 * Pico bridge. Behind it is a virtual I2C bus with exactly one slave: this
 * panel at PANEL_I2C_ADDR. Every frame goes straight into panel_proto - the
 * same code the TWI ISR uses - so protocol, rendering, buttons and LEDs
 * can be tested without the Pico bridge and the ISO1640.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

/** send one (unencoded) reply frame */
typedef void (*bridge_link_tx_fn)(const uint8_t *frame, size_t len);

void bridge_link_init(bridge_link_tx_fn tx);

/** one decoded frame from the host */
void bridge_link_handle_frame(const uint8_t *frame, size_t len);
