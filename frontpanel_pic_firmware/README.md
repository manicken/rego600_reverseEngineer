# REGO600 front panel firmware (PIC16C63A, v0.50)

This describes how the original front panel works, from an analysis of
its firmware (`bosch_ivt_rego600_display_v050_pic16c63a.hex`). Neither
the firmware nor its disassembly is in this repo.

`tools/pic14_annotate.py` is a small PIC16 disassembler plus the names and
comments from this analysis. If you have your own copy of the hex, it
makes a commented listing. Every line keeps the address and the raw
opcode, so it can be checked against the hex. `*.asm` is git-ignored here,
so the listing is not committed by mistake.

```sh
python tools/pic14_annotate.py <path>/bosch_ivt_rego600_display_v050_pic16c63a.hex > fp_v050_annotated.asm
```

The firmware is small: about 900 instructions at 0x000–0x38C, all in
page 0. It reads like compiled C. There is a call to `delay_ms()`, local
copies in RAM, and `STATUS,RP0` is set before almost every access.

## Clock and configuration

- **Crystal:** 4 MHz (XT), so one instruction cycle is 1 µs.
- **CONFIG = 0x3FFD:** XT oscillator, watchdog on, power-up timer off,
  brown-out reset on, no code protection.
- **Watchdog:** the prescaler belongs to TMR0, so the watchdog runs
  without one (about 18 ms nominal). `CLRWDT` is in the main loop and in
  the inner loop of `delay_ms`.

## Pins (derived from the code)

| Pin | Dir | Use |
|---|---|---|
| RA0–RA3 | out | LCD D4–D7 (HD44780, 4-bit) |
| RA4 | out | LCD RS. RA4 is open drain on a PIC16, so it needs a pull-up or a buffer. |
| RA5 | out | LCD R/W, always 0 (the busy flag is never read) |
| RB0/INT | in | wheel: interrupt on the falling edge |
| RB1 | in | wheel: direction, sampled in the RB0 interrupt |
| RB2 | in | button, bit 0x04 (right) |
| RB3 | in | button, bit 0x08 (middle) |
| RB4 | in | button, bit 0x10 (left) |
| RB5 | out | 4094 STROBE |
| RB6 | out | 4094 DATA |
| RB7 | out | 4094 CLOCK |
| RC0 | out | LCD E |
| RC1 | in | not used |
| RC2 | out | always low, not used by the code |
| RC3 / RC4 | – | I2C SCL / SDA (SSP slave) |
| RC5 | out | always low, not used by the code |
| RC6 | in | button, bit 0x20 (power) |
| RC7 | out | **ATTN**: set on any new button or wheel event, cleared when the master reads. Not used by the REGO firmware, which polls the panel every 500 ms. |

Notes on the pins:
- **Buttons are active low.** Port B has its internal pull-ups on
  (OPTION = 0x07, RBPU = 0). Port C has no internal pull-ups, so RC6 needs
  an external one.
- **Button names** (right, middle, left, power) come from the simulator's
  bit names. Check them on the PCB.
- **The HEF40106 near the encoder** is most likely Schmitt-trigger
  inverters on the encoder's A/B lines. In that case the falling edge on
  RB0 is a rising edge on the encoder pin.
- **RC2 and RC5** are outputs that stay low. If the 24LC16's A0 (or WP)
  is wired to one of them, it is simply tied low. The 24LC16 ignores
  A0–A2 anyway. **The firmware never talks to the 24LC16.** The SSP runs
  only as an I2C slave, and there is no bit-banged I2C anywhere.

## Start-up

1. **Ports and OPTION:** TMR0 internal clock with prescaler 1:256, port B
   pull-ups on, INT on the falling edge.
2. **LCD init:** 125 ms, then 0x3 three times (5 ms apart), 0x2, then the
   commands 0x28 0x08 0x01 0x0C 0x06 (2 ms after each).
3. **Text buffer:** filled with spaces. The start screen is written into
   it:
   ```
   row 2, col 7:  CONLEGO
   row 3, col 6:  CL83-0035
   ```
   CONLEGO is presumably the panel's maker, and CL83-0035 a part number.
4. **SSP:** I2C slave, 7-bit, SSPADD = 0x10 (address **0x08**),
   SSPCON = 0x36.
5. **Initial state:**
   - Byte A = 0.
   - Byte B = the buttons held at power-up.
   - **byte4 = 0: all LEDs stay off and the backlight is on** until the
     master writes (bit 0x40 = backlight off, see the LED table).
6. **CGRAM:** the normal set is loaded.
7. **Interrupts on:** TMR0, INT (wheel), SSP (via PEIE), GIE.

The start screen is not cleared by the first write. It stays until the
master overwrites those cells.

## Main loop

```
for (;;) {
    CLRWDT
    lcd_refresh()     // rewrites all 80 characters every pass
    leds_task()       // byte4/byte5 -> 4094
    buttons_task()    // includes a 20 ms debounce delay
    charset_task()    // byte4 bit 7 changed -> reload CGRAM
}
```

One pass takes roughly 25 ms. About 20 ms of that is the debounce delay
and about 5 ms is the display refresh (≈ 60 µs per character). So the
buttons are sampled, and the whole display rewritten, about 40 times a
second.

### Display

- **Buffer:** 80 bytes at 0xA1–0xF0 (bank 1). The rows sit at 0xA0+col,
  0xC8+col, 0xB4+col and 0xDC+col. In memory the order is therefore row
  1, row 3, row 2, row 4, which is the HD44780 DDRAM order for a 20x4
  display.
- **Refresh:** `lcd_refresh` sets DDRAM address 0 and writes all 80 bytes
  in one go. The controller's address counter jumps from 0x27 to 0x40 by
  itself.
- **No busy flag:** a fixed delay of about 34 µs comes before every
  write.

### CGRAM (byte4 bit 7)

`charset_task` reloads CGRAM whenever byte4 bit 7 changes.

- **Normal (bit 7 = 0):** only chars 0–5 are loaded.

  | Code | Glyph |
  |---|---|
  | 8 (= 0) | å |
  | 1 | Å |
  | 2 | Ä |
  | 3 | arrow down |
  | 4 | arrow up |
  | 5 | special glyph (`00 0C 10 10 0C 04 04 07`) |

  **Chars 6 and 7 are not written.** After a switch from bars back to
  normal they keep the bar shapes `03…` and `01…`. Before the first bars
  load they hold whatever the LCD had at power-up. This explains the
  commented-out 0x06/0x07 entries in the simulator's
  `front_panel_cgram_normal`.
- **Bars (bit 7 = 1):** chars 0–7 are the bar-graph shapes.

Both tables match the simulator's `front_panel_cgram_normal` and
`front_panel_cgram_bars`.

### LEDs (4094 shift register)

```
out = (byte4 & ~byte5) | (byte4 & byte5 & blink_phase)
```

Bits 0–6 are shifted out LSB first (DATA RB6, CLOCK RB7), then STROBE
(RB5) is pulsed. Because 7 bits go into the 8-stage register, the outputs
should end up like this. **Check this on the PCB.**

| 4094 output | Bit | Function |
|---|---|---|
| Q1 | 6 (0x40) | backlight **off** (inverted on the PCB, see below) |
| Q2 | 5 (0x20) | add heat |
| Q3 | 4 (0x10) | alarm |
| Q4 | 3 (0x08) | warm water |
| Q5 | 2 (0x04) | power |
| Q6 | 1 (0x02) | pump |
| Q7 | 0 (0x01) | unknown / not used |
| Q8 | – | bit 0 of the previous update (stale) |

**Backlight polarity:** the PIC shifts bit 0x40 out unchanged, and the REGO
sets it to turn the backlight *off* (30 min after the last button or wheel
activity: timer XRAM 0x1B58, flag 0x0A1C, byte4 built at 0x7E81). So the
driver after Q1 must invert, most likely a PNP transistor or P-MOSFET on the
high side. **Check on the PCB.**

**Every output, the backlight included, can blink.** The blink phase is
free running from TMR0:

- TMR0 reload is 0x3D, so 195 × 256 µs = 49.92 ms per overflow.
- Two dividers, ÷2 and ÷10, then invert the phase.
- **Result: 1 s on and 1 s off.** The phase starts *off* at power-up and
  is not synchronised to the I2C writes.

### Buttons

`buttons_task` works like this:
1. Sample RB2–RB4 and RC6.
2. Wait 20 ms.
3. Sample again.
4. If both samples are equal *and* differ from the last stable state:
   - with interrupts disabled:
     - B bits 2–5 = buttons held (active high)
     - A bits 2–5 |= **bits that changed** (a press *or* a release)
   - ATTN (RC7) = 1.

## I2C protocol (slave 0x08)

### Write: 5 bytes

| Byte | Meaning |
|---|---|
| 1 | row 1–4 |
| 2 | column 1–20 |
| 3 | character |
| 4 | byte4: LEDs, backlight, bit 7 = charset |
| 5 | byte5: blink mask |

How the write is handled:
- **Address byte:** the receive pointer is set to 5 bytes.
- **When:** the write is applied at the **5th byte**, not at STOP.
- **byte4/byte5 always apply.** The character is stored only if the row
  is 1–4 and the column is 1–20.
- **More than 5 bytes:** the extra ones overwrite a spare RAM byte (0x40)
  and are ignored.
- **Fewer than 5:** nothing is applied. The next address byte starts
  over.

### Read: 2 bytes

The whole read is handled inside the SSP interrupt:
1. ATTN (RC7) = 0.
2. Send byte A, then **busy-wait inside the ISR** for the master to clock
   it.
3. Send byte B.
4. Then: **A = 0** (always), wheel count = 0, **B &= 0x7C**. The wheel
   bits 0, 1 and 7 are cleared; the held buttons stay.

| Byte | Bits |
|---|---|
| A | bit 0 = wheel event; bits 2–5 = buttons that changed since the last read (press or release) |
| B | bits 0–1 = number of wheel steps (1–3); bits 2–5 = buttons held now; bit 7 = wheel direction |

### Wheel (INT on RB0)

On every falling edge of RB0, `count` is increased if RB1 is high and
decreased if it is low. Then:

| count | B bits 0–1 | B bit 7 |
|---|---|---|
| 0 | – | – (no event) |
| +1…+3 | count | 0 |
| ≥ +4 | 3 (saturated) | 0 |
| −1 / −2 | 1 / 2 | 1 |
| ≤ −3 | 3 | 1 |

After that, A bit 0 = 1 and ATTN = 1. The count is reset by the next
read.

There is a small quirk: B bits 0–1 are OR-ed in, not replaced. If the
direction reverses between two reads (+2 then −1), the steps field can
show 3.

### What the 500 ms polling means

The REGO firmware does not use ATTN. It reads the panel every 500 ms, so:
- **Several changes can arrive in one read.** A quick press and release
  between two reads gives A = bit, B = 0. The change is not lost, but
  it looks like a release.
- **The wheel gives at most 3 steps per read,** which is 6 steps per
  second. Faster turning is dropped.
- **Buttons held across a read** show as A = 0, B = bit.

## How the REGO firmware uses A and B

This is `decode_front_panel_input_states` at 0x84AD in the 80C552
firmware. It runs after every panel read. The two bytes are in IRAM: A at
0x70, B at 0x71.

1. **A = 0 and B = 0:** the long-press counter (IRAM 0x97) is reset to
   0, and nothing else happens.
2. **Anything else:**
   - XRAM 0x1B58 is set to 0x0708 (1800), most likely an inactivity
     timeout.
   - XRAM 0x0A1C is set to 1, an activity flag.
3. **Wheel (A bit 0):** the 16-bit value at XRAM 0x0A2E/0x0A2F is changed
   by **B & 3**. It is decreased when B bit 7 is set and increased
   otherwise. **The step count 1–3 is used**, not just "one step".
4. **Then B &= 0x7C.**
5. **B is not 0 (a button held): long-press handling.** IRAM 0x97 counts
   seconds while the polls are not all zero.

   | Button | Fires at | Action |
   |---|---|---|
   | left (0x10) | 5 | XRAM 0x0A16 = 2 |
   | right (0x04) | 10 | XRAM 0x0A16 = 4 |
   | middle (0x08) | 5 | XRAM 0x0A16 = 8 |

   Each of these also sets XRAM 0x1BF5 = 1, which means "long press
   done".
6. **B = 0 (nothing held): clicks, on release.** For each button with
   **A & ~B**:

   | Button | Action |
   |---|---|
   | power (0x20) | XRAM 0x09B6 = 1 |
   | right (0x04) | XRAM 0x09BD \|= 1 |
   | middle (0x08) | XRAM 0x09BB \|= 1 |
   | left (0x10) | XRAM 0x09B9 \|= 1 |

   For right, middle and left the click is skipped if a long press just
   fired (0x1BF5 = 1), and 0x1BF5 is then cleared.

Where the counters come from:
- **IRAM 0x96** counts Timer0 ticks: TH0:TL0 = 0x4C0B, which at
  11.0592 MHz is 50 ms.
- **IRAM 0x97** goes up by one every 20 ticks, which is 1 s. The main
  loop does this at 0x8BAE.

So the REGO firmware **acts on releases and on how long B stays set**.
The press bit in A is never used on its own. This is why the
simulator's A rule (a press stays in A while held) and the PIC's (A =
press or release, always cleared on read) give **the same result** in the
REGO firmware.

The step count of the wheel *is* used. A panel that reports one step per
read (500 ms) turns at most 2 steps per second. The PIC reports up to 3
per read, which is 6 per second.

## Differences from the simulator and the AVR panel

| What | Original PIC | Simulator / avr_front_panel |
|---|---|---|
| Byte A, buttons | bits that **changed** (press or release) since the last read; **always** cleared by a read | presses only; cleared only when `(A & 0x7C) != (B & 0x7C)`, so it repeats while the button is held |
| Wheel | up to 3 steps per read, counted in B bits 0–1, beyond that dropped | one step per read (sim: one event; AVR: queue of up to 8) |
| Wheel bits in B after a read | cleared (B &= 0x7C) | sim: B = 0 if `B & 0x83`; AVR: rebuilt every read |
| ATTN line (RC7) | high on a new event, low when read | not modelled (the REGO firmware does not use it) |
| Power-up | backlight on, LEDs off, "CONLEGO / CL83-0035" | AVR: backlight on, own splash, cleared at the first write |
| CGRAM normal chars 6/7 | keep the previous contents (bars) | AVR: fall back to the character ROM; sim: blank |
| Blink | 1 s / 1 s, free running, starts off | now the same (sim CSS 2 s period, AVR phase from power-up) |
| Debounce / sampling | 20 ms, about every 25 ms | AVR: TP223 needs none, sampled every 5 ms |

**Byte A:** the difference has no effect on the REGO firmware. It only
uses A & ~B on a release, and B for long presses (see above). **The
wheel step count** does matter: the REGO adds or subtracts B & 3, so a
panel that sends up to 3 steps per read turns three times faster.

## To check on the PCB

- **4094 outputs:** Q1–Q7 against the LEDs and the backlight (table
  above). Also check that OE is tied high.
- **24LC16:** where SDA/SCL/WP/A0 really go, and whether it sits on the
  REGO bus. It could be the controller's EEPROM placed on the panel. The
  PIC never uses it.
- **HEF4050:** probably buffers or level shifting, for example for the
  LCD lines (RA4 is open drain) or the connector lines.
- **RC6:** the pull-up for the power button.
