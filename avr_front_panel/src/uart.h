/**
 * uart.h - USART0 (D0/D1, the Nano's USB serial) with an interrupt-driven
 * receive ring and blocking transmit. Used by the direct link mode.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void uart_init(uint32_t baud);

/** next received byte, or -1 if none */
int16_t uart_getc(void);

/** blocking write */
void uart_write(const uint8_t *data, size_t len);

/** bytes received, and bytes with a framing error (wrong baud rate) or
    a hardware overrun */
void uart_stats(uint16_t *bytes, uint16_t *errors);

/** bytes lost because the receive ring was full */
uint16_t uart_overruns(void);
