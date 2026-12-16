# avr_front_panel

This is a home-made REGO600 front panel built around an ATmega328P: a
lone ATmega328P-PU programmed over ISP (see below), or an Arduino Nano or
Pro Mini (5 V / 16 MHz only) flashed through its bootloader. It runs
bare metal.

On a Pro Mini, the USB-serial adapter (e.g. FT232RL with VCCIO at 5 V)
goes on the 6-pin FTDI header. Connect DTR straight to DTR: the 100 nF
auto-reset capacitor is already on the board. The Nano pin numbers in
the tables below are the same on the Pro Mini.

The panel is an I2C slave at address `0x08` and speaks the same protocol
as the original PIC panel:

- 20x4 text on a 128x64 KS0108 graphic display, or on a real HD44780
  20x4 text LCD (`DISPLAY_HD44780=1` in `platformio.ini`, same bus and
  pins; the LCD needs ROM code A00, see PINOUT.md)
- five LEDs and the backlight
- six TP223 touch buttons: Power, Left, Middle and Right, plus Wheel
  left and Wheel right, which replace the rotary wheel

The LEDs and buttons share the display's data bus through two 74HC573
latches.

You can test it against the simulator:

```
80c552-sim  --WebSerial-->  pico_i2c_bridge  --ISO1640 (side 2 at 5 V)-->  this panel
```

In the I2C bridge box, use route "all addresses". The simulator's own
front panel stays on the bus next to this one: both show the same
screen, and the buttons of both work (their bits are ORed). If this
panel does not answer, the simulated one carries on alone. Because the panel runs at 5 V, it can also sit on the real REGO
bus.

### Direct link (no Pico, no I2C)

Close the mode switch (A2 to GND) and reset the Nano. The panel then
speaks the bridge protocol itself, over its own USB serial port at
115200 8N1:

```
80c552-sim  --WebSerial-->  Nano USB serial  (this panel, TWI off)
```

In the simulator, connect the I2C bridge box with transport "WebSerial"
to the Nano's port, the same way as to the Pico. Behind the link is a
virtual bus with exactly one slave, the panel at 0x08; other addresses
NACK. Every frame goes into the same protocol code that the TWI
interrupt uses. This tests the protocol, display, buttons and LEDs
before the Pico bridge and the ISO1640 are added.

Both raw and buffered (`T`) mode work. Opening the port resets the Nano
through DTR, so the simulator repeats HELLO until the bootloader has
finished.

## Hardware

Every used pin, part by part (MCU, KS0108, both latches, TP223,
backlight, serial, ISP, I2C), is in [PINOUT.md](PINOUT.md). The
firmware's pin definitions are in `src/config.h`.

| Signal | Nano | Port | Connects to |
|---|---|---|---|
| DB0–DB3 | D8–D11 | PB0–PB3 | KS0108 DB0–3, LED latch D0–3, button latch Q0–3 |
| DB4–DB7 | D4–D7 | PD4–PD7 | KS0108 DB4–7, LED latch D4–7, button latch Q4–7 |
| D/I | D2 | PD2 | KS0108 D/I (RS) |
| E | D3 | PD3 | KS0108 E |
| CS1 / CS2 | D12 / D13 | PB4 / PB5 | KS0108 CS1 / CS2 |
| BTN_OE | A0 | PC0 | button latch OE (active low), **10 k pull-up** |
| LED_LE | A1 | PC1 | LED latch LE (active high), **10 k pull-down** |
| SDA / SCL | A4 / A5 | PC4 / PC5 | I2C bus |
| TX / RX | D0 / D1 | PD0 / PD1 | bootloader, direct link |
| MODE | A2 | PC2 | mode switch to GND = direct link (internal pull-up, read at power-up) |

- **KS0108:** connect R/W to GND, which makes the display write only.
  The bus is then only ever driven by the MCU, plus the button latch
  while OE is low. Connect RST to an RC network or the MCU reset.
  Contrast pot on Vo/Vee. Modules differ in CS polarity and sometimes
  in which half is CS1: see `KS0108_CS_ACTIVE_LOW` and `KS0108_CS_SWAP`.
- **Button latch:** a 74HC573 with LE tied high, so it is transparent
  and works as a tri-state buffer. Its inputs:

  | Input | Button |
  |---|---|
  | D0 | Wheel right |
  | D1 | Wheel left |
  | D2 | Right |
  | D3 | Middle |
  | D4 | Left |
  | D5 | Power |
  | D6, D7 | spare (tie low) |

  TP223 modules in their default mode are active high and momentary. Do
  not touch them during power-up, because they calibrate then.
- **LED latch:** a 74HC573 with OE tied to GND. Its outputs are byte 4
  of the protocol, bit for bit:

  | Output | Function |
  |---|---|
  | Q1 | Pump |
  | Q2 | Power |
  | Q3 | Warm water |
  | Q4 | Alarm |
  | Q5 | Add heat |
  | Q6 | Backlight, **through a MOSFET or transistor** |
  | Q0, Q7 | spare |

  Use low-current LEDs (3–5 mA). A '573 output is not meant for more.
- **I2C:** there are no pull-ups on the panel side. On the bench, use
  4.7 k to 5 V on ISO1640 side 2. The REGO board has its own.

## Lone ATmega328P-PU (DIP-28)

The firmware uses port names (PB0, PD4, ...), not Arduino pin numbers,
so the same code runs on a lone chip.

| DIP pin | Port | Use | DIP pin | Port | Use |
|---|---|---|---|---|---|
| 1 | RESET | 10 k to VCC, ISP | 15 | PB1 | DB1 |
| 2 | PD0 | RXD (direct link) | 16 | PB2 | DB2 |
| 3 | PD1 | TXD (direct link) | 17 | PB3 | DB3 / **ISP MOSI** |
| 4 | PD2 | KS0108 D/I | 18 | PB4 | KS0108 CS1 / **ISP MISO** |
| 5 | PD3 | KS0108 E (10 k pull-down) | 19 | PB5 | KS0108 CS2 / **ISP SCK** |
| 6 | PD4 | DB4 | 20 | AVCC | **to VCC** (also powers port C!) |
| 7 | VCC | 5 V, 100 nF | 21 | AREF | 100 nF to GND (or open) |
| 8 | GND | | 22 | GND | |
| 9 | XTAL1 | 16 MHz crystal, 22 pF to GND | 23 | PC0 | button latch OE (10 k pull-up) |
| 10 | XTAL2 | 16 MHz crystal, 22 pF to GND | 24 | PC1 | LED latch LE (10 k pull-down) |
| 11 | PD5 | DB5 | 25 | PC2 | mode switch to GND |
| 12 | PD6 | DB6 | 26 | PC3 | spare |
| 13 | PD7 | DB7 | 27 | PC4 | SDA |
| 14 | PB0 | DB0 | 28 | PC5 | SCL |

- **AVCC must be connected even without the ADC.** It supplies port C:
  OE, LE, the mode switch and I2C.
- **The ISP pins share the bus.** PB3/PB4/PB5 are also DB3, CS1 and CS2.
  During ISP the chip is held in reset and all its pins float, so:
  - The **10 k pull-up on the button latch's OE is required.** Without
    it the latch can drive DB3 = MOSI against the programmer, and
    programming fails.
  - A 10 k pull-down on KS0108 E and on LED LE keeps the display and
    the LEDs from picking up garbage. The display is re-initialised at
    start anyway, so this is cosmetic.

### Programming over ISP (env `bare_isp`, no bootloader)

```sh
pio run -e bare_isp -t fuses    # once per new chip
pio run -e bare_isp -t upload
```

- **Fuses:** L=0xFF (crystal, no CKDIV8), H=0xD9 (no bootloader),
  E=0xFD (BOD 2.7 V).
- **New chips:** a chip straight from the distributor runs on the
  internal RC at 1 MHz. The ISP clock must then be below ~250 kHz until
  the fuses are written.
- **Watchdog:** with no bootloader, it is always safe and enabled.
- **PICkit 2** (`upload_protocol = pickit2`, normal PICkit 2 firmware).
  This is the pin mapping of avrdude's pickit2 driver; check it against
  the avrdude documentation before connecting:

  | PICkit 2 pin | AVR |
  |---|---|
  | 1 (VPP/MCLR) | RESET (1) |
  | 2 (VDD) | VCC |
  | 3 (GND) | GND |
  | 4 (PGD) | MISO (18) |
  | 5 (PGC) | SCK (19) |
  | 6 (AUX) | MOSI (17) |

  Power the board from its own supply. The backlight and display draw
  more current than a programmer should supply.
- **Other programmers:** change `upload_protocol` to `usbasp`,
  `avrispmkII`, or `stk500v1` (Arduino as ISP, with `upload_port`).

The direct link then needs a 5 V USB-serial adapter (FTDI, CH340,
CP2102):

| Adapter | AVR |
|---|---|
| TX | RXD (pin 2) |
| RX | TXD (pin 3) |
| GND | GND |

Without a bootloader, DTR is not needed. Opening the port then does not
reset the chip, and HELLO is answered at once.

## Build and flash

```sh
pio run                                  # both build without warnings
pio run -e nano_optiboot -t upload       # newer Nano (Optiboot, 115200), watchdog on
pio run -e nano_oldboot  -t upload       # older Nano (57600), watchdog off
pio run -e promini_5v    -t upload       # Pro Mini 5 V/16 MHz + USB-serial adapter (57600), watchdog off
```

The watchdog is only enabled with Optiboot. The old Nano bootloader gets
stuck in a reset loop after a watchdog reset.

The font in `src/font.h` is generated from the simulator's character
data, so both look the same. Regenerate it after changing that data:

```sh
node tools/gen_font.js            # reads ../80c552-sim
```

## Firmware structure

| File | What it does |
|---|---|
| `twi_slave.c` | TWI ISR, byte by byte. The hardware stretches SCL until each byte is handled, like the PIC. |
| `panel_proto.c` | protocol: 5-byte writes into a 20x4 shadow buffer, 2-byte reads with the simulator's clearing rules, wheel step queue |
| `text_display.c` | draws changed cells, 1x2 scaled (`TEXT_DOUBLE_HEIGHT`); a charset switch redraws chars 1..8 |
| `panel_io.c` | button scan (TP223, no debouncing), wheel auto-repeat, LED blinking |
| `ks0108.c`, `hd44780.c`, `hal_avr.c` | display and bus access |
| `bridge_link.c`, `uart.c`, `slip.c` | direct link: bridge protocol v2 over serial, virtual bus with the panel at 0x08 |

The I2C ISR only touches RAM. The data bus is used only by the main
loop. A short tap between two reads from the master is still reported:
presses are latched until they have been read.

## Host test

The protocol, button, LED and rendering logic runs on a PC against a
simulated KS0108. The screen is printed as ASCII art.

```sh
cd host_test
gcc -std=c11 -Wall -I../src host_test.c ../src/panel_proto.c ../src/panel_io.c \
    ../src/text_display.c ../src/ks0108.c -o host_test && ./host_test
# with -DTEXT_X0=1 it also tests a character split across the two KS0108 halves

gcc -std=c11 -Wall -I../src link_test.c ../src/bridge_link.c ../src/slip.c \
    ../src/panel_proto.c ../src/panel_io.c -o link_test && ./link_test

gcc -std=c11 -Wall -DDISPLAY_HD44780=1 -I../src hd44780_test.c ../src/panel_proto.c \
    ../src/panel_io.c ../src/text_display.c ../src/hd44780.c -o hd44780_test && ./hd44780_test
```
