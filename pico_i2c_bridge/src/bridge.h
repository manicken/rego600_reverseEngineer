/**
 * bridge.h - the raw protocol state machine, independent of USB
 * (so it can be unit-tested on a PC against a simulated bus).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "i2c_bitbang.h"

/* largest reply frame (before SLIP): cmd, seq, status, failedAt + read data */
#define BRIDGE_MAX_READ 250
#define BRIDGE_MAX_REPLY (4 + BRIDGE_MAX_READ)

/** send one (unencoded) frame to the host */
typedef void (*bridge_tx_fn)(const uint8_t *frame, size_t len);

void bridge_init(bb_i2c_t *bus, bridge_tx_fn tx, const char *name);

/** one decoded frame from the host */
void bridge_handle_frame(const uint8_t *frame, size_t len, uint32_t now_ms);

/** call regularly: releases a bus the host has left open too long */
void bridge_poll(uint32_t now_ms);

/** the host closed the port: release the bus if it is open */
void bridge_host_gone(void);

/** async error frame to the host */
void bridge_send_error(uint8_t code, const char *text);

/** a transfer is in progress (START sent, no STOP yet) */
bool bridge_bus_open(void);
