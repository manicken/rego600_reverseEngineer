# avr_front_panel: pinout

Every pin the front panel uses, part by part. The firmware's pin
definitions are in `src/config.h` and `src/hal_avr.c`. If this file and
the code disagree, the code is right; fix this file.

```
                 shared 8-bit bus (DB0-DB7)
   ATmega328P  ============================+===================+==================+
     PB0-PB3 = DB0-DB3                     |                   |                  |
     PD4-PD7 = DB4-DB7               KS0108 DB0-DB7     LED latch D0-D7   button latch Q0-Q7
                                     (write only)       (LE = PC1)        (OE = PC0)
                                                        Q -> LEDs         D <- TP223
```

## 1. ATmega328P

The columns are: the label on a Pro Mini or Nano board ("D" is left out:
`2` = D2), the port bit, and the pin number on a DIP-28 ATmega328P-PU.

### Signals

| Board | Port | DIP-28 | Signal | Connects to | Note |
|---|---|---|---|---|---|
| 8 | PB0 | 14 | DB0 | KS0108 DB0 (7), LED '573 D0 (2), button '573 Q0 (19) | |
| 9 | PB1 | 15 | DB1 | KS0108 DB1 (8), LED '573 D1 (3), button '573 Q1 (18) | |
| 10 | PB2 | 16 | DB2 | KS0108 DB2 (9), LED '573 D2 (4), button '573 Q2 (17) | |
| 11 | PB3 | 17 | DB3 | KS0108 DB3 (10), LED '573 D3 (5), button '573 Q3 (16) | also ISP MOSI |
| 4 | PD4 | 6 | DB4 | KS0108 DB4 (11), LED '573 D4 (6), button '573 Q4 (15) | |
| 5 | PD5 | 11 | DB5 | KS0108 DB5 (12), LED '573 D5 (7), button '573 Q5 (14) | |
| 6 | PD6 | 12 | DB6 | KS0108 DB6 (13), LED '573 D6 (8), button '573 Q6 (13) | |
| 7 | PD7 | 13 | DB7 | KS0108 DB7 (14), LED '573 D7 (9), button '573 Q7 (12) | |
| 2 | PD2 | 4 | LCD D/I | KS0108 D/I (4) | |
| 3 | PD3 | 5 | LCD E | KS0108 E (6) | 10 k pull-down (recommended) |
| 12 | PB4 | 18 | LCD CS1 | KS0108 CS1 (15) | also ISP MISO |
| 13 | PB5 | 19 | LCD CS2 | KS0108 CS2 (16) | also ISP SCK; the Nano/Pro Mini LED sits on this pin |
| A0 | PC0 | 23 | BTN_OE | button '573 /OE (1) | active low, **10 k pull-up required** |
| A1 | PC1 | 24 | LED_LE | LED '573 LE (11) | active high, 10 k pull-down (recommended) |
| A2 | PC2 | 25 | MODE | switch to GND | internal pull-up, read at power-up: open = I2C, closed = direct link |
| A4 | PC4 | 27 | SDA | I2C bus | no pull-up on the panel |
| A5 | PC5 | 28 | SCL | I2C bus | no pull-up on the panel |
| RXI / 0 | PD0 | 2 | RXD | USB-serial TX | bootloader, direct link |
| TXO / 1 | PD1 | 3 | TXD | USB-serial RX | bootloader, direct link |

On a Pro Mini, A4/A5 (and A6/A7) are on the extra row along the bottom
edge of the variant used here, not on the long side rows.

### Supply, clock, reset (lone DIP-28 chip only)

On a Pro Mini or Nano these are already on the board.

| DIP-28 | Name | Connects to |
|---|---|---|
| 1 | RESET | 10 k to VCC, ISP pin, KS0108 RST (17) if not on its own RC |
| 7 | VCC | 5 V, 100 nF to GND |
| 8 | GND | GND |
| 9 | XTAL1 | 16 MHz crystal, 22 pF to GND |
| 10 | XTAL2 | 16 MHz crystal, 22 pF to GND |
| 20 | AVCC | **5 V** (supplies port C: OE, LE, MODE, I2C), 100 nF to GND |
| 21 | AREF | 100 nF to GND, or open |
| 22 | GND | GND |

### Not used

| Board | Port | DIP-28 | Note |
|---|---|---|---|
| A3 | PC3 | 26 | free GPIO |
| A6, A7 | ADC6, ADC7 | – | analog inputs only, no port bit (TQFP/QFN only) |
| – | PB6, PB7 | 9, 10 | crystal |
| – | PC6 | 1 | RESET |

## 2. KS0108 display (Solomon LM6321, 20 pins)

The 20-pin pinout of this module. Other KS0108 modules can differ,
especially pins 1–3 and 15–18: check the datasheet of yours.

| Pin | Name | Connects to |
|---|---|---|
| 1 | VSS | GND |
| 2 | VDD | 5 V |
| 3 | VO | contrast pot wiper (10–20 k pot between VDD and VEE) |
| 4 | D/I (RS) | PD2 |
| 5 | R/W | **GND** (write only) |
| 6 | E | PD3 |
| 7–14 | DB0–DB7 | bus DB0–DB7 (see the table above) |
| 15 | CS1 | PB4, left half |
| 16 | CS2 | PB5, right half |
| 17 | RST | MCU RESET, or its own RC (10 k to 5 V, 100 nF to GND) |
| 18 | VEE | negative voltage output, to one end of the contrast pot |
| 19 | LED+ (A) | 5 V, through a series resistor if the module has none |
| 20 | LED− (K) | drain of the backlight MOSFET (see section 5) |

If CS is active low on your module, or the halves come out swapped, set
`KS0108_CS_ACTIVE_LOW` or `KS0108_CS_SWAP` in `src/config.h`.

## 2b. HD44780 20x4 text LCD (instead of the KS0108)

Build with `-DDISPLAY_HD44780=1` (`platformio.ini`). Same bus and control
pins as the KS0108, 8-bit mode; CS1/CS2 (PB4/PB5) are not used. Standard
16-pin pinout; check your module, some 20x4 boards put pins 15/16 elsewhere.

| Pin | Name | Connects to |
|---|---|---|
| 1 | VSS | GND |
| 2 | VDD | 5 V |
| 3 | V0 | contrast pot wiper (10 k pot between 5 V and GND) |
| 4 | RS | PD2 |
| 5 | R/W | **GND** (write only) |
| 6 | E | PD3 (10 k pull-down recommended) |
| 7–14 | DB0–DB7 | bus DB0–DB7 |
| 15 | A (LED+) | 5 V, through a series resistor if the module has none |
| 16 | K (LED−) | drain of the backlight MOSFET (see section 5) |

The REGO sends HD44780 character codes for ROM code **A00** (Japanese):
0xDF degree sign, 0xE1 ä, 0xEF ö, 0x7E/0x7F arrows. A module with ROM A02
shows other characters there. The 8 CGRAM characters are loaded from the
simulator's tables (normal and bars set, switched by byte 4 bit 7).

## 3. Button latch: 74HC573 #1 (inputs → bus)

LE tied high makes the latch transparent, so it works as a tri-state
buffer: the buttons reach the bus only while /OE is low.

| Pin | Name | Connects to |
|---|---|---|
| 1 | /OE | PC0, **10 k pull-up to 5 V** |
| 2 | D0 | TP223 "wheel right" OUT |
| 3 | D1 | TP223 "wheel left" OUT |
| 4 | D2 | TP223 "right" OUT |
| 5 | D3 | TP223 "middle" OUT |
| 6 | D4 | TP223 "left" OUT |
| 7 | D5 | TP223 "power" OUT |
| 8 | D6 | GND (spare) |
| 9 | D7 | GND (spare) |
| 10 | GND | GND |
| 11 | LE | **5 V** |
| 12 | Q7 | bus DB7 |
| 13 | Q6 | bus DB6 |
| 14 | Q5 | bus DB5 |
| 15 | Q4 | bus DB4 |
| 16 | Q3 | bus DB3 |
| 17 | Q2 | bus DB2 |
| 18 | Q1 | bus DB1 |
| 19 | Q0 | bus DB0 |
| 20 | VCC | 5 V, 100 nF to GND |

Note that Q0–Q7 run in reverse order on pins 19 to 12.

## 4. LED latch: 74HC573 #2 (bus → LEDs)

/OE tied low: the outputs are always on and hold the last value latched
on the falling edge of LE. The outputs are byte 4 of the panel protocol,
bit for bit.

| Pin | Name | Connects to |
|---|---|---|
| 1 | /OE | **GND** |
| 2–9 | D0–D7 | bus DB0–DB7 |
| 10 | GND | GND |
| 11 | LE | PC1, 10 k pull-down |
| 12 | Q7 | spare (byte 4 bit 7 = charset select, not an LED) |
| 13 | Q6 | backlight MOSFET gate (see section 5) |
| 14 | Q5 | LED "add heat" (tillsats) |
| 15 | Q4 | LED "alarm" |
| 16 | Q3 | LED "warm water" (varmvatten) |
| 17 | Q2 | LED "power" |
| 18 | Q1 | LED "pump" |
| 19 | Q0 | spare |
| 20 | VCC | 5 V, 100 nF to GND |

Each LED: Qn → resistor → LED anode, cathode to GND. Keep it at 3–5 mA
(about 680 Ω–1 k for a red LED at 5 V); a '573 output is not meant for
more.

## 5. Backlight driver

The backlight draws about 100 mA, far more than a '573 output can give, so
Q6 switches it through a logic-level N-MOSFET on the low side. Q6 high =
backlight on (the firmware inverts the REGO's "backlight off" bit).

| From | To |
|---|---|
| 5 V | 10 Ω → KS0108 LED+ (19), current limit (leave out if the module has its own resistor) |
| LED '573 Q6 (13) | 1 k → MOSFET gate |
| MOSFET gate | 8k2 to GND (keeps it off during reset; gate ≈ 4.5 V when on) |
| MOSFET source | GND |
| MOSFET drain | KS0108 LED− (20) |

Any logic-level N-MOSFET rated well above 100 mA works. A BC547 is at its
100 mA limit; use a BC337 (470 Ω base resistor) if it has to be a BJT.

## 6. TP223 touch buttons (×6)

| TP223 pin | Connects to |
|---|---|
| VCC | 5 V |
| GND | GND |
| I/O (OUT) | button '573 D0–D5 (see section 3) |

Default mode (no jumpers): active high, momentary, which is what the
firmware expects (`BUTTON_ACTIVE_LOW 0`). Do not touch the pads during
power-up, because they calibrate then.

## 7. Mode switch

| From | To |
|---|---|
| PC2 (A2) | switch → GND |

Read once at power-up. Open: I2C slave at 0x08 (normal). Closed: direct
link over the serial port at 115200 8N1.

## 8. USB-serial adapter (FT232RL, VCCIO at 5 V)

| FT232RL | Pro Mini | Lone chip |
|---|---|---|
| DTR | DTR (100 nF is on the board) | not used (no bootloader) |
| TXD | RXI | RXD, DIP pin 2 |
| RXD | TXO | TXD, DIP pin 3 |
| VCC | VCC (optional, only if nothing else powers the board) | – |
| GND | GND | GND |

## 9. ISP (lone chip, env `bare_isp`)

| PICkit 2 pin | AVR | DIP-28 |
|---|---|---|
| 1 VPP/MCLR | RESET | 1 |
| 2 VDD | VCC | 7 |
| 3 GND | GND | 8 |
| 4 PGD | MISO (PB4) | 18 |
| 5 PGC | SCK (PB5) | 19 |
| 6 AUX | MOSI (PB3) | 17 |

PB3/PB4/PB5 are also DB3, CS1 and CS2. This is why the 10 k pull-up on
the button latch's /OE is required: without it the latch can drive DB3
(MOSI) against the programmer.

## 10. I2C to the bus

The panel has no pull-ups of its own.

| Panel | Bench (Pico bridge) | REGO600 |
|---|---|---|
| SDA (PC4) | ISO1640 SDA2 (7), 4.7 k to 5 V | panel connector SDA |
| SCL (PC5) | ISO1640 SCL2 (6), 4.7 k to 5 V | panel connector SCL |
| GND | ISO1640 GND2 (5) | panel connector GND |
| 5 V | ISO1640 VCC2 (8) | panel connector 5 V |

The REGO board has its own pull-ups. The panel connector pinout is in
`../schematic/`.

### Pico side of the bridge (for reference)

| Pico | Physical pin | Connects to |
|---|---|---|
| GP4 | 6 | ISO1640 #1 SDA1 (2), pull-up to 3V3 |
| GP5 | 7 | ISO1640 #1 SCL1 (3), pull-up to 3V3 |
| GP6 / GP7 | 9 / 10 | reserved for bus B (ISO1640 #2, MITM) |
| 3V3(OUT) | 36 | ISO1640 VCC1 (1) |
| GND | 8 (or any GND) | ISO1640 GND1 (4) |

Do not connect Pico GND to the panel/REGO GND, or the isolation is lost.
More in `../pico_i2c_bridge/README.md`.
