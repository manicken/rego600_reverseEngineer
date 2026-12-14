/**
 * config.h - pins and timing. Everything can be overridden from CMake
 * (target_compile_definitions) or the command line (-DBUS_A_FREQ_HZ=...).
 */
#pragma once

#define BRIDGE_NAME "rego600 pico-i2c-bridge 0.2"

// ---- bus A: bridge = I2C master (towards the real front panel) ----------
// GP4/GP5 are also the hardware I2C0 pins, should hardware I2C ever be
// wanted here. Through an ISO1640: Pico on side 1, REGO bus on side 2.
#ifndef BUS_A_SDA_PIN
#define BUS_A_SDA_PIN 4
#endif
#ifndef BUS_A_SCL_PIN
#define BUS_A_SCL_PIN 5
#endif

// ---- bus B: reserved for the MITM step (bridge = slave towards the
// REGO600 controller, on hardware I2C1). Only parked as inputs for now.
#ifndef BUS_B_SDA_PIN
#define BUS_B_SDA_PIN 6
#endif
#ifndef BUS_B_SCL_PIN
#define BUS_B_SCL_PIN 7
#endif

// SCL frequency. The REGO600 runs its bus at ~100 kHz.
#ifndef BUS_A_FREQ_HZ
#define BUS_A_FREQ_HZ 100000
#endif

// Internal ~50 kOhm pull-ups in addition to the external ones (the
// ISO1640 side 1 needs proper external pull-ups; these only keep the
// lines defined when nothing is connected).
#ifndef BUS_INTERNAL_PULLUPS
#define BUS_INTERNAL_PULLUPS 1
#endif

// A slave holding SCL low longer than this fails the byte with status 0x03.
// Keep it below the simulator's host timeout (default 1000 ms).
#ifndef STRETCH_TIMEOUT_US
#define STRETCH_TIMEOUT_US 500000
#endif

// If the host leaves the bus open (START without STOP) for this long - e.g.
// the simulator was stopped or hit a breakpoint mid-transfer - the bridge
// sends STOP itself so the real bus is not blocked forever.
#ifndef BUS_HOLD_TIMEOUT_MS
#define BUS_HOLD_TIMEOUT_MS 2000
#endif

// activity LED (on-board LED of the plain Pico; not available on Pico W)
#ifdef PICO_DEFAULT_LED_PIN
#define ACTIVITY_LED_PIN PICO_DEFAULT_LED_PIN
#endif
#define ACTIVITY_LED_MS 30
