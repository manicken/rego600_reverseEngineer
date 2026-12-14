# avr_front_panel

This is a home-made REGO600 front panel built around an ATmega328P, for
example an Arduino Nano. It runs bare metal and is flashed through the
normal bootloader.

The panel is an I2C slave at address `0x08` and speaks the same protocol
as the original PIC panel:

- 20x4 text on a 128x64 KS0108 graphic display
- five LEDs and the backlight
- six TP223 touch buttons: Power, Left, Middle and Right, plus Wheel
  left and Wheel right, which replace the rotary wheel

The LEDs and buttons share the display's data bus through two 74HC573
latches.

You can test it against the simulator:

```
80c552-sim  --WebSerial-->  pico_i2c_bridge  --ISO1640 (side 2 at 5 V)-->  this panel
```

In the I2C bridge box, use route "all addresses" and "mirror writes to
local device". The simulated LCD and this panel then show the same
screen. Because the panel runs at 5 V, it can also sit on the real REGO
bus.

## Hardware

The full pin map is in `src/config.h`.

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
| TX / RX | D0 / D1 | PD0 / PD1 | free: bootloader / serial |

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

## Build and flash

```sh
pio run                                  # both build without warnings
pio run -e nano_optiboot -t upload       # newer Nano (Optiboot, 115200), watchdog on
pio run -e nano_oldboot  -t upload       # older Nano (57600), watchdog off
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
| `ks0108.c`, `hal_avr.c` | display and bus access |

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
```
