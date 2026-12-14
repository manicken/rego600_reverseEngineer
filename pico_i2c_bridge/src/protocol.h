/**
 * protocol.h - I2C bridge wire protocol, version 2.
 *
 * Must match 80c552-sim/80c552/i2c_bridge.js (the reference description
 * is in that file's header). Summary:
 *
 *   frame (SLIP encoded): [cmd, seq, payload...]
 *   reply: [cmd | 0x20, seq, status, ...]
 *
 *   'H' [H, seq]             -> 'h' [h, seq, status, protoVer, name...]
 *   'S' [S, seq, repeated]   -> -           (repeated) START
 *   'A' [A, seq, sla]        -> 'a' [a, seq, status]
 *   'W' [W, seq, byte]       -> 'w' [w, seq, status]
 *   'R' [R, seq, aa]         -> 'r' [r, seq, status, byte]
 *   'P' [P, seq]             -> -           STOP
 *   'T' [T, seq, flags, sla, n, data...]   (v2) a whole transfer
 *                            -> 't' [t, seq, status, failedAt, read data...]
 *       flags: bit0 STOP at the end (always after a failure),
 *              bit1 NO_START: continue an open write, data only
 *       sla R/W=0: write data; R/W=1: read n bytes (ACK all but the last)
 *       failedAt: 0xFF ok, 0 address, k data byte k (1-based)
 *
 *   async: 'L' [L, 0, text...]   'E' [E, 0, code, text...]
 */
#pragma once

#define PROTO_VERSION 2

#define CMD_HELLO 'H'
#define CMD_START 'S'
#define CMD_ADDR 'A'
#define CMD_WRITE 'W'
#define CMD_READ 'R'
#define CMD_STOP 'P'
#define CMD_TRANS 'T'
#define CMD_LOG 'L'
#define CMD_ERROR 'E'
#define REPLY_BIT 0x20

#define T_FLAG_STOP 0x01
#define T_FLAG_NO_START 0x02
#define T_FAILED_NONE 0xFF

#define ST_ACK 0x00
#define ST_NACK 0x01
#define ST_BUS_ERROR 0x02
#define ST_SLAVE_TIMEOUT 0x03
#define ST_UNKNOWN_CMD 0xFE

// codes in async 'E' frames
#define ERR_BUS_HOLD_TIMEOUT 0x01 // host left the bus open, STOP sent by the bridge
#define ERR_BUS_STUCK 0x02        // recovery could not free the bus
#define ERR_BAD_FRAME 0x03        // runt / oversized frame dropped
#define ERR_HOST_GONE 0x04        // host closed the port with the bus open, STOP sent
