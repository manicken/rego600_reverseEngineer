/**
 * i2c_bus.js
 *
 * Drives the 80C552's on-chip I2C-bus controller (SIO1: S1CON/S1STA/
 * S1DAT/S1ADR) as an I2C **master**, and lets you attach virtual slave
 * devices to it by 7-bit address. Slave mode (the 80C552 responding to
 * someone else's START) is not implemented - see the note at the bottom
 * if you need that instead.
 *
 * ---- How the real hardware's protocol maps to events here ----
 *
 * S1CON bits:  CR2(7) ENS1(6) STA(5) STO(4) SI(3) AA(2) CR1(1) CR0(0)
 *
 * Firmware drives the bus by setting STA/STO/AA and writing S1DAT, then
 * clearing SI to tell the hardware "go". The hardware performs one bus
 * action, updates S1STA with a status code, sets SI again, and waits.
 * This module reproduces that handshake synchronously (no real bus
 * timing) by listening on S1CON.setlistener for exactly those two
 * events:
 *
 *   STA 0->1   -> issue (repeated) START, status 0x08, SI=1
 *   SI  1->0   -> "go": perform whatever the current FSM state implies
 *                 (send address+R/W, send/receive a data byte, ...),
 *                 update status, SI=1 again
 *   STO 0->1   -> issue STOP, auto-clear STO, status 0xF8, no SI pulse
 *                 (matches real hardware - STOP does not raise SI)
 *
 * Status codes implemented (master mode only):
 *   0x08  START transmitted
 *   0x10  repeated START transmitted
 *   0x18  SLA+W sent, ACK received      0x20  SLA+W sent, NACK received
 *   0x28  data sent, ACK received       0x30  data sent, NACK received
 *   0x40  SLA+R sent, ACK received      0x48  SLA+R sent, NACK received
 *   0x50  data received, ACK returned   0x58  data received, NACK returned (last byte)
 *   0xF8  idle / no relevant state
 *
 * These match the standard Philips/NXP I2C-bus status table used across
 * the 80C51 I2C-equipped derivatives; double-check against your own
 * datasheet copy if you need bit-exact behaviour for timing-sensitive
 * firmware (arbitration-lost / bus-error codes aren't modeled - there's
 * only ever one master here).
 */

const I2C_BIT = { CR2: 0x80, ENS1: 0x40, STA: 0x20, STO: 0x10, SI: 0x08, AA: 0x04, CR1: 0x02, CR0: 0x01 }

/**
 * A virtual I2C slave device. Implement whichever of these your device
 * needs - see RegisterAddressedDevice below for a ready-made pattern
 * that covers most simple sensors/EEPROMs/RTCs.
 *
 * @typedef {Object} I2CDevice
 * @property {(isRead: boolean) => boolean} start
 *   Called when this device's address is put on the bus. Return true to
 *   ACK (device present, ready), false to NACK.
 * @property {(byte: number) => boolean} write
 *   Master is sending a byte to this device. Return true to ACK.
 * @property {() => number} read
 *   Master is clocking a byte out of this device (0-255).
 * @property {() => void} [stop]
 *   Called on STOP while this device was the active target. Optional.
 */

function I2CBus() {
    this.devices = new Map() // 7-bit address -> I2CDevice
    // Optional bus-level external backend (e.g. the USB I2C bridge in
    // i2c_bridge.js). See setExternal() for the interface.
    this.external = null
    this.externalOpts = { route: "all", mirrorLocal: true }
}

/**
 * Route bus traffic to an external backend instead of (or in addition to)
 * the virtual devices. Unlike an I2CDevice the backend sees the raw bus:
 * START, address, every byte, STOP - and it may answer asynchronously.
 *
 * backend interface:
 *   start(repeated)   (repeated) START on the external bus, no answer
 *   address(slaByte)  -> op   SLA+R/W, op.ack once done
 *   write(byte)       -> op   op.ack once done
 *   read(aa)          -> op   op.byte once done; aa = ACK (true) or NACK after the byte
 *   stop()            STOP, no answer
 *   stall(op)         called each time the bus wants a result that isn't
 *                     there yet (op.done === false): the backend decides
 *                     whether simulated time keeps running (clock
 *                     stretching) or the CPU is frozen until it arrives
 *
 * an op is any object with `done` that later becomes true, with `ack`
 * (address/write) or `byte` (read) filled in.
 *
 * opts.route:       "all"       every address goes external, local devices are bypassed
 *                   "unclaimed" only addresses without a local device go external
 * opts.mirrorLocal: (default true) with route "all", the local device on the
 *                   same address stays on the bus next to the external one,
 *                   as if both were wired to the same lines:
 *                   - the address is ACKed if either side ACKs; when only
 *                     the local device does, the transaction is local
 *                   - writes go to both (only the external ACK counts)
 *                   - reads go to both; the byte returned is
 *                     local.mergeExternalRead(extByte, localByte) if the
 *                     device has it (the front panel ORs its button bits),
 *                     otherwise the external byte
 *                   Turn it off only when the external side IS the local
 *                   device (the mock loopback), or it gets every byte twice.
 */
I2CBus.prototype.setExternal = function (backend, opts = {}) {
    this.external = backend
    this.externalOpts = Object.assign({ route: "all", mirrorLocal: true }, opts)
}

I2CBus.prototype.clearExternal = function () {
    this.external = null
}

I2CBus.prototype.isExternalAddress = function (address7) {
    if (!this.external) return false
    if (this.externalOpts.route === "unclaimed") return !this.devices.has(address7)
    return true
}

I2CBus.prototype.attach = function (address7, device) {
    if (address7 < 0 || address7 > 0x7F) throw new RangeError("I2C address must be 0-0x7F")
    this.devices.set(address7, device)
    return device
}

I2CBus.prototype.detach = function (address7) {
    this.devices.delete(address7)
}

/**
 * Wire the bus controller's master state machine into cpu.S1CON /
 * S1STA / S1DAT. Requires install_80c552_peripherals(cpu) to have run
 * first.
 *
 * @param {_51cpu} cpu
 * @param {I2CBus} bus
 */
let _cpu = null;
function install_i2c_master(cpu, bus) {
	_cpu = cpu;
    const S1CON = cpu.S1CON
    const S1STA = cpu.S1STA
    const S1DAT = cpu.S1DAT

    // internal FSM, not visible as an SFR - mirrors what real SIO1
    // hardware tracks internally between SI pulses
    let fsm = "idle"        // idle | addr-pending | tx | rx
    let activeAddr = -1
    let activeDevice = null

    // external bus (bus.external) state
    let extOpen = false        // a START has gone out externally without a STOP yet
    let activeExternal = false // the current addressed slave is on the external bus
    let mirrorDevice = null    // local device next to the external one (mirrorLocal)

    function closeExternal() {
        if (extOpen && bus.external) bus.external.stop()
        extOpen = false
        activeExternal = false
        if (mirrorDevice) {
            if (mirrorDevice.stop) mirrorDevice.stop()
            mirrorDevice = null
        }
    }

    function setStatus(code) { S1STA._value = code & 0xFF }
    function setSI() { S1CON._value = S1CON._value | I2C_BIT.SI;  /*_cpu.interruptPending.i2c = true;*/ }
	
	/*cpu.irqEmitters.push(function() {
		if ((S1CON._value & I2C_BIT.SI) &&
			(S1CON._value & I2C_BIT.ENS1)) {
			//console.log("i2c irq");
			return 5;
		}
		return -1;
	});*/
	

/*
    S1CON.setlistener.push((oldval, newval) => {
        if (!(newval & I2C_BIT.ENS1)) return // SIO1 disabled: ignore bus activity
		
        const staRising = (newval & I2C_BIT.STA) && !(oldval & I2C_BIT.STA)
        const siFalling = !(newval & I2C_BIT.SI) && (oldval & I2C_BIT.SI)
        const stoRising = (newval & I2C_BIT.STO) && !(oldval & I2C_BIT.STO)

        if (stoRising) {
            if (activeDevice && activeDevice.stop) activeDevice.stop()
            fsm = "idle"; activeDevice = null; activeAddr = -1
            setStatus(0xF8)
            S1CON._value = newval & ~I2C_BIT.STO // hardware auto-clears STO
            return
        }

        if (staRising) {
			//console.log("I2C START detected");
            // (repeated) START - real hardware distinguishes 0x08 vs 0x10
            // only when a transfer was already in progress
            const repeated = fsm !== "idle"
            fsm = "addr-pending"
            activeDevice = null; activeAddr = -1
            setStatus(repeated ? 0x10 : 0x08)
            setSI()
			//console.log("S1CON after SI set:", S1CON._value.toString(16));
            return
        }

        if (siFalling) {
			//console.log("I2C siFalling detected");
            const aa = newval & I2C_BIT.AA

            if (fsm === "addr-pending") {
                const slaByte = S1DAT.get()
                const addr7 = (slaByte >> 1) & 0x7F
                const isRead = (slaByte & 0x01) === 1
                const dev = bus.devices.get(addr7)
                const ack = dev ? dev.start(isRead) : false

				//console.log("address rx:" + addr7,dev);
                if (ack) {
                    activeDevice = dev; activeAddr = addr7
                    fsm = isRead ? "rx" : "tx"
                    setStatus(isRead ? 0x40 : 0x18)
                } else {
                    fsm = "idle"
                    setStatus(isRead ? 0x48 : 0x20)
                }
                setSI()
                return
            }

            if (fsm === "tx") {
                const byte = S1DAT.get()
                const ack = activeDevice ? activeDevice.write(byte) : false
                setStatus(ack ? 0x28 : 0x30)
                setSI()
                return
            }
            
            if (fsm === "rx") {
                const byte = activeDevice ? activeDevice.read() : 0xFF
                S1DAT._value = byte & 0xFF
                setStatus(aa ? 0x50 : 0x58)
                setSI()
                return
            }

        }
    });*/

    // -----------------------------------------------------------------------------
// I2C timing
// -----------------------------------------------------------------------------
//
// Number of CPU cycles required for one complete I2C byte transfer.
//
// One I2C byte consists of:
//   8 data bits + 1 ACK/NACK bit = 9 SCL clocks
//
// Set this according to the actual 80C552 oscillator / S1CON clock settings.
// For now this is configurable rather than assuming a particular oscillator.
//
// Example:
//   100 kHz I2C -> 90 us per byte
//
// With an 11.0592 MHz 8051:
//   1 machine cycle = 12 / 11.0592 MHz = 1.085 us
//   90 us ~= 83 machine cycles
//
let i2cCyclesPerByte = 158;//83; 158 is taken from real HW timing as there is some delay between startbit and the transfer of data, the clock is around 100kHz

let i2cTransferCycles = 0;
let i2cTransferPending = null;


// -----------------------------------------------------------------------------
// Complete a pending I2C bus transfer
// -----------------------------------------------------------------------------

function completeI2CTransfer() {

    const transfer = i2cTransferPending;
    i2cTransferPending = null;

    if (!transfer)
        return;

    // -------------------------------------------------------------------------
    // External bus: the answer comes back asynchronously (USB round trip).
    // Until it is there the byte is not finished - like clock stretching.
    // The backend's stall() decides if simulated time runs on meanwhile
    // (stretch) or the CPU is frozen (freeze).
    // -------------------------------------------------------------------------
    if (transfer.op) {
        if (!transfer.op.done) {
            i2cTransferPending = transfer;
            i2cTransferCycles = 1;
            if (bus.external) bus.external.stall(transfer.op);
            return;
        }
        completeExternalTransfer(transfer);
        return;
    }

    // -------------------------------------------------------------------------
    // Clock stretching: the active slave holds SCL low, the byte is not
    // finished and SI is not set until holdSCL() returns false again
    // (a slave that never lets go hangs the transfer, as on a real bus)
    // -------------------------------------------------------------------------
    if (activeDevice && activeDevice.holdSCL && activeDevice.holdSCL(transfer.type)) {
        i2cTransferPending = transfer;
        i2cTransferCycles = 1;
        return;
    }

    // -------------------------------------------------------------------------
    // Address transfer
    // -------------------------------------------------------------------------

    if (transfer.type === "address") {

        const slaByte = transfer.byte;
        const addr7 = (slaByte >> 1) & 0x7F;
        const isRead = (slaByte & 0x01) === 1;

        const dev = bus.devices.get(addr7);
        const ack = dev ? dev.start(isRead) : false;

        if (ack) {

            activeDevice = dev;
            activeAddr = addr7;
            fsm = isRead ? "rx" : "tx";

            setStatus(isRead ? 0x40 : 0x18);

        } else {

            fsm = "idle";
            activeDevice = null;
            activeAddr = -1;

            setStatus(isRead ? 0x48 : 0x20);
        }

        setSI();
        return;
    }
    // -------------------------------------------------------------------------
    // Master -> slave
    // -------------------------------------------------------------------------
    if (transfer.type === "tx") {
        const byte = transfer.byte;
        const ack = activeDevice ? activeDevice.write(byte) : false;
        setStatus(ack ? 0x28 : 0x30);
        setSI();
        return;
    }
    // -------------------------------------------------------------------------
    // Slave -> master
    // -------------------------------------------------------------------------
    if (transfer.type === "rx") {
        const byte = activeDevice ? activeDevice.read() : 0xFF;
        S1DAT._value = byte & 0xFF;
        // AA was sampled when SI was cleared.
        setStatus(transfer.aa ? 0x50 : 0x58);
        setSI();
        return;
    }
}

// -----------------------------------------------------------------------------
// Finish an external transfer whose answer has arrived
// -----------------------------------------------------------------------------

function completeExternalTransfer(transfer) {
    const op = transfer.op;

    if (transfer.type === "address") {
        const isRead = (transfer.byte & 0x01) === 1;
        const addr7 = (transfer.byte >> 1) & 0x7F;

        // the local device on the same address takes part too (mirrorLocal)
        let local = null;
        if (bus.externalOpts.mirrorLocal) {
            const dev = bus.devices.get(addr7);
            if (dev && dev.start(isRead)) local = dev;
        }

        if (op.ack) {
            activeExternal = true;
            mirrorDevice = local;
            activeAddr = addr7;
            fsm = isRead ? "rx" : "tx";
            setStatus(isRead ? 0x40 : 0x18);
        } else if (local) {
            // only the local device answered: a plain local transaction
            // (the external START stays open until the STOP)
            activeExternal = false;
            activeDevice = local;
            activeAddr = addr7;
            fsm = isRead ? "rx" : "tx";
            setStatus(isRead ? 0x40 : 0x18);
        } else {
            // the external START stays open - firmware will send STOP
            fsm = "idle";
            activeExternal = false;
            activeAddr = -1;
            setStatus(isRead ? 0x48 : 0x20);
        }
        setSI();
        return;
    }

    if (transfer.type === "tx") {
        if (mirrorDevice) mirrorDevice.write(transfer.byte);
        setStatus(op.ack ? 0x28 : 0x30);
        setSI();
        return;
    }

    if (transfer.type === "rx") {
        let byte = op.byte & 0xFF;
        if (mirrorDevice) {
            const localByte = mirrorDevice.read();
            if (mirrorDevice.mergeExternalRead)
                byte = mirrorDevice.mergeExternalRead(byte, localByte) & 0xFF;
        }
        S1DAT._value = byte;
        setStatus(transfer.aa ? 0x50 : 0x58);
        setSI();
        return;
    }
}

// -----------------------------------------------------------------------------
// Peripheral timing
// -----------------------------------------------------------------------------

_cpu.peripheral_ticks.push((cycles) => {

    //console.log(_cpu.simulate_real_i2c_timing);
    if (_cpu.simulate_real_i2c_timing.value == false) {
        //console.log("direct i2c");
        completeI2CTransfer();
    }
    if (i2cTransferCycles <= 0)
        return;

    i2cTransferCycles -= cycles;

    if (i2cTransferCycles <= 0) {
        i2cTransferCycles = 0;
        completeI2CTransfer();
    }
});

// -----------------------------------------------------------------------------
// S1CON listener
// -----------------------------------------------------------------------------
S1CON.setlistener.push((oldval, newval) => {
    //console.log(cpu.getCallStackString());
    if (!(newval & I2C_BIT.ENS1))
        return;

    const staRising = (newval & I2C_BIT.STA) && !(oldval & I2C_BIT.STA);
    const siFalling = !(newval & I2C_BIT.SI) && (oldval & I2C_BIT.SI);
    const stoRising = (newval & I2C_BIT.STO) && !(oldval & I2C_BIT.STO);

    // -------------------------------------------------------------------------
    // STOP
    // -------------------------------------------------------------------------
    if (stoRising) {
        // STOP itself is currently still handled synchronously.
        // The actual bus timing can be added later if desired.
        if (activeDevice && activeDevice.stop)
            activeDevice.stop();
        closeExternal();

        fsm = "idle";
        activeDevice = null;
        activeAddr = -1;

        i2cTransferPending = null;
        i2cTransferCycles = 0;

        setStatus(0xF8);

        // Hardware auto-clears STO
        S1CON._value = newval & ~I2C_BIT.STO;

        return;
    }

    // -------------------------------------------------------------------------
    // START
    // -------------------------------------------------------------------------

    if (staRising) {

        const repeated = fsm !== "idle";

        fsm = "addr-pending";

        activeDevice = null;
        activeAddr = -1;

        // The external START is sent lazily, together with the address,
        // once we know the address is routed external (see below).
        activeExternal = false;
        if (mirrorDevice) {
            if (mirrorDevice.stop) mirrorDevice.stop();
            mirrorDevice = null;
        }

        setStatus(repeated ? 0x10 : 0x08);

        // START is currently reported immediately.
        //
        // If you later want cycle-accurate START timing, this can also
        // become a pending peripheral transfer.
        setSI();

        return;
    }

    // -------------------------------------------------------------------------
    // SI cleared = start next I2C bus operation
    // -------------------------------------------------------------------------
    if (siFalling) {

        // Don't start another transfer while one is already active.
        if (i2cTransferPending)
            return;

        const aa = !!(newval & I2C_BIT.AA);
        // ---------------------------------------------------------------------
        // SLA + R/W
        // ---------------------------------------------------------------------
        if (fsm === "addr-pending") {
            // Important:
            // Capture S1DAT now. The CPU may continue executing while the
            // actual I2C transfer takes place.
            const slaByte = S1DAT.get();
            const addr7 = (slaByte >> 1) & 0x7F;
            if (bus.isExternalAddress(addr7)) {
                // (repeated) START + SLA go out now; the round trip overlaps
                // the simulated byte time
                bus.external.start(extOpen);
                extOpen = true;
                const op = bus.external.address(slaByte);
                i2cTransferPending = { type: "address", byte: slaByte, op: op };
            } else {
                // repeated START moved from an external slave to a local one
                if (extOpen) closeExternal();
                i2cTransferPending = { type: "address", byte: slaByte };
            }
            i2cTransferCycles = i2cCyclesPerByte;
            return;
        }
        // ---------------------------------------------------------------------
        // TX: master -> slave
        // ---------------------------------------------------------------------
        if (fsm === "tx") {
            // Capture the byte when the transfer starts.
            const byte = S1DAT.get();
            const op = (activeExternal && bus.external) ? bus.external.write(byte) : undefined;
            i2cTransferPending = { type: "tx", byte: byte, op: op };
            i2cTransferCycles = i2cCyclesPerByte;
            return;
        }

        // ---------------------------------------------------------------------
        // RX: slave -> master
        // ---------------------------------------------------------------------
        if (fsm === "rx") {
            // AA must be sampled when the master starts the transfer.
            //
            // The slave's read() is deliberately NOT called yet.
            // It happens only when the 9 I2C clocks have elapsed.
            const op = (activeExternal && bus.external) ? bus.external.read(aa) : undefined;
            i2cTransferPending = { type: "rx", aa: aa, op: op };
            i2cTransferCycles = i2cCyclesPerByte;
            return;
        }
    }
});

    cpu.i2c = { bus, I2C_BIT }
    return bus
}

/**
 * Ready-made virtual device pattern covering most simple I2C peripherals
 * (EEPROMs, RTCs, sensors with a register file): first byte written
 * after START sets an internal register pointer; subsequent writes
 * store to registers[pointer++]; a read (after repeated START, or a
 * fresh START on this address) streams registers[pointer++] outward.
 * Pointer wraps at `registers.length`.
 *
 * Usage:
 *   const eeprom = new RegisterAddressedDevice(256) // 256-byte EEPROM
 *   bus.attach(0x50, eeprom)
 *   eeprom.registers[0x00] = 0x42 // pre-seed contents if useful
 */
function RegisterAddressedDevice(size = 256) {
    this.registers = new Uint8Array(size)
    this._ptr = 0
    this._awaitingPointerByte = false
}

RegisterAddressedDevice.prototype.start = function (isRead) {
    // a fresh/repeated START always ACKs; if it's a write, the very
    // next byte is treated as the register pointer, not data
    this._awaitingPointerByte = !isRead
    return true
}

RegisterAddressedDevice.prototype.write = function (byte) {
    if (this._awaitingPointerByte) {
        this._ptr = byte % this.registers.length
        this._awaitingPointerByte = false
        return true
    }
    this.registers[this._ptr] = byte & 0xFF
    this._ptr = (this._ptr + 1) % this.registers.length
    return true
}

RegisterAddressedDevice.prototype.read = function () {
    const v = this.registers[this._ptr]
    this._ptr = (this._ptr + 1) % this.registers.length
    return v
}

if (typeof module !== "undefined" && module.exports) {
    module.exports = { I2CBus, install_i2c_master, RegisterAddressedDevice, I2C_BIT }
}
