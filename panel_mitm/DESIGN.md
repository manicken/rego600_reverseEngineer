# panel_mitm: design

A small MCU between the REGO600 controller and its front panel. It passes
the panel traffic through, mirrors what the controller shows on the
display to a UART, and lets a host on that UART (an ESP32 running dalhal,
or a PC) press buttons and turn the wheel.

Status: the platform independent core (`core/`) is written and tested on
a PC (`host_test/`). The AVR and Pico layers are not written yet.

## Goals

- **The panel keeps working without the host.** The host can reboot,
  take an OTA update or crash; the controller and the panel never notice.
  No bypass relays or fallback circuits.
- **Dumb and fixed.** The MITM firmware has no network, no OTA and no
  configuration. All logic that may change lives in the host.
- **Two platforms, one core.** ATmega328P (Nano / Pro Mini, 5 V) and
  Raspberry Pi Pico (RP2040). The protocol logic is plain C, shared, and
  tested on a PC.
- **Works without a real panel**, so the host alone can run the
  controller (and for bench tests).

## Topology

```
 REGO600 controller           MITM                         real front panel
 (I2C master, 0x08 polls)
   SDA/SCL ======== bus R ==> [ slave 0x08 ]
                              [  core      ] == bus P ==> PIC16C63A panel (slave 0x08)
                              [  master    ]
                              [  UART      ] --(isolation)--> host (ESP32 / PC)
```

- **Bus R** (controller side): the MITM is the slave at 0x08, in place of
  the panel. Hardware I2C slave, so it can stretch SCL.
- **Bus P** (panel side): the MITM is the master. Bit-banged on the AVR,
  bit-banged or hardware on the Pico. The panel no longer sees the
  controller directly.
- Only the panel connector is split. Anything else on the controller's
  own I2C bus stays where it is.

## The panel protocol (what the core must reproduce)

From the analysis of the original panel firmware
(`../frontpanel_pic_firmware/README.md`) and the controller firmware.

**Write, 5 bytes:** `row (1-4)`, `col (1-20)`, `char`, `byte4`, `byte5`.

| byte4 bit | Meaning | byte5 |
|---|---|---|
| 0x02 | pump LED | same bits: blink |
| 0x04 | power LED | |
| 0x08 | warm water LED | |
| 0x10 | alarm LED | |
| 0x20 | add heat LED | |
| 0x40 | backlight **off** (set 30 min after the last button activity) | |
| 0x80 | CGRAM set: 0 = normal, 1 = bars (chars 1-8) | |

**Read, 2 bytes: A, B.**

| Byte | Bits |
|---|---|
| A | bit 0 = wheel event; bits 2-5 = buttons that changed since the last read |
| B | bits 0-1 = wheel steps (1-3); bits 2-5 = buttons held now; bit 7 = wheel direction (1 = decrease) |

Buttons: 0x04 right, 0x08 middle, 0x10 left, 0x20 power. After a read
the panel clears A and the wheel bits (B &= 0x7C).

**How the controller uses it** (decode at 0x84AD, polled every 500 ms):

- Clicks act on **release**: for each bit in `A & ~B`, and only when B = 0.
- Long press: B held for 5 s (left, middle) or 10 s (right), counted in
  whole seconds.
- Wheel: the value changes by `B & 3` steps, so up to 3 steps per read.
- Any non-zero read restarts the 30 min backlight timer.

## Core behaviour

### Writes (controller -> panel)

1. The slave ACKs all 5 bytes at full speed (no stretching) and stores
   them in the **shadow**: 20x4 chars, byte4, byte5.
2. The cell is marked **dirty for the panel**, even if the char did not
   change (like the controller talking to the panel directly, so a panel
   that reset itself gets healed). The main loop forwards dirty cells to
   the panel on bus P, each with the current byte4/byte5. An LED-only
   change goes out with the last written cell. This is state based, not a
   packet queue: it cannot overflow, and a burst of writes to one cell
   costs one transfer.
3. If the char or byte4/byte5 changed, the cell or the LED bytes are
   marked **dirty for the UART mirror** (see below).
4. If the panel does not answer, forwarding stops; the controller's reads
   keep probing it. When a read succeeds again, the **whole shadow is
   sent to the panel** (resync).

Like the panel: bytes 4/5 always apply, the char only for a valid row and
column; fewer than 5 bytes apply nothing.

### Reads (controller <- panel)

1. On the read address the slave **holds SCL low**.
2. The main loop reads A and B from the panel on bus P (~0.3 ms at
   100 kHz). A read always goes before any forwarding, so the stretch
   lasts at most one transfer in progress plus the read.
3. It merges them with the injected state (next section) and releases
   SCL with the merged A; B follows.
4. If the panel does not answer (NACK or bus error), the panel part is
   0 and only the injected state is returned. The MITM always ACKs the
   controller.

The original panel also stretches SCL on reads (it busy-waits inside its
interrupt), so the controller is known to tolerate a short stretch.
**To verify:** how long it tolerates (target < 1 ms).

Panel reads that are not zero are also reported to the host (`K` frame),
so the host sees the user's presses.

### Injection

The host sets a **held mask** (bits 0x04-0x20) and queues **wheel
steps**. The core keeps the same rules as the panel, per controller read:

- `A_inj` = held-mask bits that changed since the last read; `B_inj` =
  the held mask.
- Wheel: up to 3 queued steps in one direction go into one read
  (B bits 0-1 = count, bit 7 = direction, A bit 0 = 1). The rest waits
  for the next read.
- Merged answer: `A = A_panel | A_inj`, `B = B_panel | B_inj`. If both
  have a wheel event in the same read, the panel's goes out and the
  injected steps wait one read.

**Safety:** a held mask is released by the MITM itself if the host does
not refresh it within **15 s** (longer than the 10 s long press). A host
that reboots mid-press cannot leave a button held.

### UART mirror

The mirror is **state based**: the main loop sends the dirty cells and
LED bytes whenever the UART has room. A slow link never falls behind or
loses the final state; a full-screen refresh from the controller
coalesces into at most 80 cell frames. The host can ask for the whole
shadow at any time (`R` -> `S`), e.g. after its own reboot.

## UART protocol

- 115200 8N1 (250000 is exact on a 16 MHz AVR if more is ever needed).
- SLIP frames (RFC 1055, the same `slip.c` as the bridge and the AVR
  panel): `[cmd] [payload...] [crc8]`.
- CRC-8, polynomial 0x07, init 0x00, over cmd and payload. Frames with a
  bad CRC are dropped.
- Row and column are 1-based, as on the I2C bus.

### MITM -> host

| Cmd | Payload | When |
|---|---|---|
| `h` | proto version, platform (0 = AVR, 1 = Pico), name (ASCII) | at boot and on `H` |
| `C` | row, col, char | a cell changed |
| `L` | byte4, byte5 | LED/charset/backlight bytes changed |
| `S` | byte4, byte5, 80 chars (row 1 col 1 ... row 4 col 20) | on `R` |
| `K` | A, B | the real panel returned a non-zero read |
| `P` | status: 0 = panel OK, 1 = no answer, 2 = bus error | when it changes, and on `H` |
| `a` | cmd being acknowledged, status (0 = OK, 1 = bad payload) | reply to `B` / `W` |

### Host -> MITM

| Cmd | Payload | Meaning |
|---|---|---|
| `H` | - | hello: answer with `h` and `P` |
| `R` | - | send the whole shadow (`S`) |
| `B` | held mask | set the injected held buttons; also refreshes the 15 s timeout |
| `W` | steps (int8, + = increase) | queue wheel steps |

Examples, as the host sees them:

- **Click "right":** `B 04`, wait > 0.5 s (one controller read), `B 00`.
- **Long press "left":** `B 10`, wait 5.5 s (refresh within 15 s), `B 00`.
- **Turn the wheel 5 steps up:** `W 05`. Goes out as 3 + 2 over two reads.

## Hardware

### AVR variant (ATmega328P, 5 V)

- **Power** from the controller's 5 V on the panel connector, so the
  MITM lives exactly as long as the controller, like the original panel.
  About 10-15 mA.
- **Bus R:** hardware TWI on PC4/PC5 (A4/A5). The controller side
  already has pull-ups.
- **Bus P:** bit-banged master on two free pins (open drain emulated with
  the DDR register, as in `../pico_i2c_bridge/src/i2c_bitbang.c`). The
  MITM must provide the **pull-ups for bus P** (e.g. 4.7 k to 5 V), since
  the panel side is now its own bus.
- **UART to the host:** through a digital isolator with one channel each
  way (ADuM1201, ISO7721, pi121, CA-IS3721): 5 V on the MITM side, 3.3 V
  on the ESP32 side, so it level-shifts too. The host has its own supply.
- Flashed over USB through the bootloader (Nano) or ISP. No vendor IDE.

### Pico variant (RP2040, 3.3 V)

- **Bus R:** hardware I2C1 as slave on GP6/GP7 (reserved for this in the
  bridge). **Bus P:** the bridge's bit-bang master on GP4/GP5.
- 3.3 V, so both buses need level shifting. Either two ISO1640 (the MITM
  and the host then form their own isolated domain with their own
  supply), or non-isolated shifters (PCA9306) with the MITM powered from
  the controller and the UART isolated as on the AVR.
- **Host link:** UART0 (GP0/GP1) to the ESP32, or **USB CDC** straight to
  a PC or the simulator for development.

### Isolation

The isolation belongs between the controller domain and the host domain.
The controller and the panel share a ground already; isolating bus R and
bus P from each other gains nothing when the MITM is powered from the
controller.

## Software structure

```
panel_mitm/
  core/        plain C, no hardware: slave protocol, shadow + dirty maps,
               injection, UART frames (mitm_core.c, slip.c)
  avr/         TWI slave ISR, bit-bang master, UART, PlatformIO
  pico/        I2C1 slave, i2c_bitbang.c, UART / USB CDC, pico-sdk CMake
  host_test/   the core against a simulated controller, panel and host
```

- The core is driven by a few calls from the platform layer (API in
  `core/mitm_core.h`): slave events from the I2C ISR (write begin, byte,
  read begin, read byte, stop), `mitm_panel_next_job` / `_write_done` /
  `_read_done` for bus P, `mitm_uart_rx` / `mitm_uart_tx` for the host
  link, and `mitm_tick` with the time in ms.
- Host test:
  `cd host_test && gcc -std=c11 -Wall -Wextra -I../core core_test.c ../core/mitm_core.c ../core/slip.c -o core_test && ./core_test`
- On an ATmega328P the core is about 2.3 KB flash and 700 B RAM; 256 B
  of that is the SLIP receive buffer, which can be cut with
  `-DSLIP_MAX_FRAME=16` (host frames are at most 3 bytes plus CRC).
- Reused code: `slip.c` (bridge and AVR panel), the write/read rules
  from `avr_front_panel/src/panel_proto.c`, and
  `pico_i2c_bridge/src/i2c_bitbang.c` (ported to AVR registers).
- A watchdog on both platforms. The slave must keep ACKing even if the
  panel side hangs, so bus P transfers have timeouts (as in the bridge).

## Failure behaviour

| Failure | Result |
|---|---|
| host off, rebooting or updating | nothing for the controller or panel; injected buttons released after 15 s at most |
| UART noise | bad CRC, frame dropped |
| real panel missing or broken | the controller still gets answers (injection only); host gets `P 1` |
| MITM itself dead | panel dead, as with a broken original panel. Watchdog and fixed firmware keep this rare |

## Open questions

- How long the controller tolerates SCL stretching on a read, and what it
  does if the panel never answers (alarm?). Measure on the real unit.
- Whether the controller ever uses repeated START or other addresses on
  the panel connector.
- Whether B bit 0x40 (inside the 0x7C mask) is ever set by any panel.
- Whether the controller expects the panel's start-up state (backlight
  on, LEDs off) before its first write; the MITM forwards nothing until
  then.
