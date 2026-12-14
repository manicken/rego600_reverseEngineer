# pico_i2c_bridge

Raspberry Pi Pico firmware that connects the simulator's I2C bus to a
real I2C bus. The simulated 80C552 stays the bus master, and the Pico
carries out its transfers on real wires. It works in two modes, chosen
in the simulator:

- **raw:** every bus event (START, the address, each byte, STOP) is its
  own command. The simulated firmware gets the real slave's ACK/NACK and
  data for every byte.
- **buffered (`T`, protocol v2):** a whole write from START to STOP is
  one frame, and the firmware does not wait for it. A read with a known
  length (prefetch, e.g. `08:2` for the front panel) is one round trip.

The simulator side is in `80c552-sim/80c552/i2c_bridge.js` (protocol
reference in its file header) and `80c552-sim/panels/panel_i2c_bridge.js`
(the "I2C bridge (raw)" box under the front panel).

```
 browser (simulator)  --USB CDC, SLIP frames-->  Pico  --bit-banged I2C-->  ISO1640  -->  real front panel
```

## Build

You can build it with the Raspberry Pi Pico VS Code extension: open this
folder and press Compile. The extension's SDK is used (2.2.0, toolchain
14_2_Rel1).

From a shell:

```sh
cmake -S . -B build -G Ninja
ninja -C build            # -> build/pico_i2c_bridge.uf2
```

`PICO_BOARD` defaults to `pico`. To change pins or timing, pass `-D`
options or edit `src/config.h`.

## Flash

- **Hold BOOTSEL while plugging in the Pico.** Then copy
  `pico_i2c_bridge.uf2` to the RPI-RP2 drive.
- **Or use the 1200 baud touch.** Open the port at 1200 baud and the
  bridge reboots into BOOTSEL. Then run
  `picotool load -x build/pico_i2c_bridge.uf2`.

The device enumerates as "REGO600 I2C bridge", a CDC serial port with
VID:PID 2E8A:000A.

## Wiring (two ISO1640)

| Pico pin   | Use                                                        |
|------------|------------------------------------------------------------|
| GP4        | bus A SDA → ISO1640 #1 SDA1                                |
| GP5        | bus A SCL → ISO1640 #1 SCL1                                |
| GP6 / GP7  | bus B, reserved for the MITM step (ISO1640 #2), high-impedance for now |
| 3V3(OUT)   | ISO1640 VCC1 + side 1 pull-ups                             |
| GND        | ISO1640 GND1                                               |

- **Pico on side 1, REGO bus on side 2.** Side 1 of the ISO1640 uses
  shifted low levels to prevent latch-up. That works with a single
  strong driver such as an MCU. Side 2 has standard I2C levels and takes
  5 V.
- **Power side 2 from the REGO side** (VCC2/GND2 from the panel
  connector's 5 V/GND). Do not connect Pico GND to REGO GND, or the
  isolation is lost.
- **Side 1 needs external pull-ups to 3V3.** Use the value from the
  ISO1640 datasheet; a few kΩ is typical. The Pico's internal pull-ups
  (~50 kΩ, `BUS_INTERNAL_PULLUPS`) only keep the lines defined while
  nothing is connected. The REGO bus already has its own pull-ups on
  side 2, so check what is there before adding more.
- **Check the low level on side 1.** The ISO1640's low output level on
  side 1 is higher than a normal I2C low. The RP2040 has VIL max
  ≈ 0.8 V at 3.3 V. Compare this with the datasheet value and check it
  with a scope on the first bring-up. ACKs and read data from the slave
  arrive at the Pico through that output.

The panel connector pinout is in `../schematic/`.

## Behaviour

- **Bit-bang master at 100 kHz** (`BUS_A_FREQ_HZ`). Every phase is a
  separate call, which hardware I2C can't do; an address-only phase, for
  example, is not possible with the RP2040's hardware I2C block.
  Between commands SCL is held low.
- **Clock stretching is honoured.** If a slave holds SCL for more than
  500 ms (`STRETCH_TIMEOUT_US`), the byte fails with status 0x03. USB is
  serviced while waiting.
- **Bus-hold timeout.** If the host leaves the bus open for more than
  2 s (`BUS_HOLD_TIMEOUT_MS`), the bridge sends STOP itself and reports
  an `E` frame. This happens if the simulator is stopped or hits a
  breakpoint mid-transfer, so the real bus is never blocked for long.
  A/W/R then fail with "bus error" until the next START.
- **DTR drop.** When the port is closed with the bus open, the bridge
  sends STOP.
- **Bus recovery.** At boot, after errors, and when a STOP fails, the
  bridge sends up to 9 clocks and then START+STOP with SCL kept high.
- **The on-board LED** blinks on every received frame.

## Protocol (v2)

All frames are SLIP-encoded as `[cmd, seq, payload...]`. A reply uses the
same letter in lower case with the same `seq`.

| Command                | Reply                          |
|------------------------|--------------------------------|
| `H`                    | `h status protoVer name...`    |
| `S repeated`           | none                           |
| `A sla`                | `a status`                     |
| `W byte`               | `w status`                     |
| `R aa`                 | `r status byte`                |
| `P`                    | none                           |
| `T flags sla n data…`  | `t status failedAt readdata…`  |

- **Status codes:** 00 ACK, 01 NACK, 02 bus error, 03 slave timeout,
  FE unknown command.
- **Async frames:** `L` (log) and `E` (error code + text).
- **`T` flags:** bit 0 = STOP at the end (always sent after a failure),
  bit 1 = continue an open write (no START/address).
- **`failedAt`:** 0xFF = ok, 0 = the address, k = data byte k.
- **Limits:** a read returns at most 250 bytes. The simulator sends at
  most 240 data bytes per frame and splits longer writes.

## Testing without hardware

In the simulator, choose "mock loopback" as the transport. The mock
behaves like this firmware but drives the simulator's own devices.
