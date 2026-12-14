/**
 * port.h - the few things that differ between the AVR build and the
 * host (PC) unit tests.
 */
#pragma once

#include <stdint.h>

#ifdef __AVR__
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#define PGM_BYTE(p) pgm_read_byte(p)
/* save SREG, disable interrupts ... restore */
#define CRITICAL_BEGIN { uint8_t _sreg = SREG; cli();
#define CRITICAL_END SREG = _sreg; }
#else
#define PROGMEM
#define PGM_BYTE(p) (*(const uint8_t *)(p))
#define CRITICAL_BEGIN {
#define CRITICAL_END }
#endif
