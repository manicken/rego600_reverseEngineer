/**
 * i2c_bridge.js
 *
 * Connects the simulated 80C552 I2C bus to a REAL I2C bus through a USB
 * bridge (pico_i2c_bridge: a Raspberry Pi Pico acting as I2C master),
 * over WebSerial. Plugged into the bus as its external backend:
 * I2CBus.setExternal().
 *
 * ---- Mode "raw" ----
 *
 * Every bus event is forwarded as it happens: START, SLA+R/W, each data
 * byte, STOP. The firmware gets the REAL slave's ACK/NACK for every byte
 * and real read data, which makes it work against any I2C device without
 * knowing its protocol. Cost: one USB round trip (~1-2 ms) per byte.
 *
 * ---- Mode "buffered" (protocol v2) ----
 *
 * A write transaction is collected from START to STOP (or a repeated
 * START) and sent as ONE 'T' frame. The firmware gets an optimistic ACK
 * for every byte at once - nobody waits for the bridge. The real outcome
 * comes back in the 't' reply; a NACK / error found there is logged and
 * counted ("deferred NACKs").
 * Reads can't be collected: the firmware decides per byte (AA) whether to
 * go on and needs the data before it continues. So:
 *   - addresses with a prefetch length (e.g. 0x08:2, the front panel) are
 *     read with one 'T' frame of that many bytes (one round trip); the
 *     firmware's read() calls are then served from it. Reading more or
 *     fewer bytes than prefetched is logged.
 *   - other addresses are read in raw mode, byte by byte.
 *
 * While a byte waits for its answer the bus is "clock stretched". What
 * the simulated firmware sees of that wait is chosen by waitMode:
 *
 *   "freeze"   the CPU is frozen (cpu.freeze) until the answer is there:
 *              simulated time stands still, the bridge is invisible to the
 *              firmware - every byte takes exactly the simulated byte time
 *   "stretch"  the CPU keeps running: the firmware sees a slave that holds
 *              SCL for the round-trip time, like a slow real slave - its
 *              timeouts / watchdog handling get exercised
 *
 * ---- Wire protocol, version 2 ----
 *
 * Each frame is SLIP-encoded (utils/slip.js): [cmd, seq, payload...]
 * seq is a 1-byte counter set by the host and echoed in the reply.
 * Commands are ASCII capitals, a reply is the same letter in lower case
 * (cmd | 0x20), which keeps hex dumps readable.
 *
 *   host -> bridge                         bridge -> host
 *   'H' 0x48 [H, seq]                      'h' [h, seq, status, protoVer, name ascii...]
 *   'S' 0x53 [S, seq, repeated]            - (no reply) (repeated) START
 *   'A' 0x41 [A, seq, sla]                 'a' [a, seq, status]          SLA+R/W
 *   'W' 0x57 [W, seq, byte]                'w' [w, seq, status]          write byte
 *   'R' 0x52 [R, seq, aa]                  'r' [r, seq, status, byte]    read byte, then
 *                                                                        ACK (aa=1) / NACK (aa=0)
 *   'P' 0x50 [P, seq]                      - (no reply) STOP
 *   'T' 0x54 [T, seq, flags, sla, n, data...]                            (v2) a whole transfer:
 *                                          't' [t, seq, status, failedAt, read data...]
 *        flags bit0 STOP     send STOP at the end (always done after a failure)
 *              bit1 NO_START continue an open write: no START / address, just data
 *        sla   R/W = 0: write data...; R/W = 1: read n bytes (ACK all but the last)
 *        status   as below, of the phase that failed (ACK if none did)
 *        failedAt 0xFF all done, 0 = the address, k = data byte k (1-based)
 *
 *   async, bridge -> host:
 *   'L' 0x4C [L, 0, text ascii...]         log line from the bridge firmware
 *   'E' 0x45 [E, 0, code, text ascii...]   error not tied to a command
 *
 *   status: 0x00 ACK / ok
 *           0x01 NACK
 *           0x02 bus error (SDA/SCL stuck, arbitration lost)
 *           0x03 slave held SCL longer than the bridge's own timeout
 *           0xFE unknown command
 *
 * The bridge executes frames strictly in order, so replies come back in
 * order too. START and STOP have no reply, so START+SLA reach it
 * back-to-back. For 'A' the bridge sends START (if requested by the
 * preceding 'S') and the address, and reports the slave's ACK - it must NOT
 * clock any data byte. Between bytes it holds SCL low (a master is allowed
 * to) until the next command arrives.
 */

const I2C_BRIDGE_PROTO_VERSION = 2

const I2C_BRIDGE_CMD = {
    HELLO: 0x48, // 'H'
    START: 0x53, // 'S'
    ADDR: 0x41,  // 'A'
    WRITE: 0x57, // 'W'
    READ: 0x52,  // 'R'
    STOP: 0x50,  // 'P'
    TRANS: 0x54, // 'T' (v2)
    LOG: 0x4C,   // 'L' async
    ERROR: 0x45, // 'E' async
}
const I2C_BRIDGE_REPLY = 0x20 // reply = cmd | 0x20

const I2C_BRIDGE_T_STOP = 0x01
const I2C_BRIDGE_T_NO_START = 0x02
const I2C_BRIDGE_T_MAX_DATA = 240 // per 'T' frame (bridge frame buffer: 256)

const I2C_BRIDGE_STATUS = {
    ACK: 0x00,
    NACK: 0x01,
    BUS_ERROR: 0x02,
    SLAVE_TIMEOUT: 0x03,
    UNKNOWN_CMD: 0xFE,
    HOST_TIMEOUT: 0x100, // host side only: no reply in time (not on the wire)
}

function i2cBridgeStatusText(status) {
    switch (status) {
        case 0x00: return "ACK"
        case 0x01: return "NACK"
        case 0x02: return "bus error"
        case 0x03: return "slave timeout"
        case 0xFE: return "unknown cmd"
        case 0x100: return "no reply (host timeout)"
        default: return "status 0x" + status.toString(16)
    }
}

/** "08:2, 0x50:4" -> Map(addr7 -> byte count) */
function i2cBridgeParsePrefetch(text) {
    const map = new Map()
    for (const part of String(text || "").split(/[\s,;]+/)) {
        if (!part) continue
        const m = /^(?:0x)?([0-9a-f]{1,2}):(\d{1,3})$/i.exec(part)
        if (!m) throw new Error(`bad prefetch entry "${part}" (expected addr:len, addr in hex)`)
        const addr = parseInt(m[1], 16), len = parseInt(m[2], 10)
        if (addr > 0x7F || len < 1 || len > I2C_BRIDGE_T_MAX_DATA) throw new Error(`bad prefetch entry "${part}"`)
        map.set(addr, len)
    }
    return map
}

/**
 * Bus backend (see I2CBus.setExternal) speaking the protocol above over
 * any frame transport.
 *
 * transport interface:
 *   send(frame: Uint8Array)       send one frame (the transport does the SLIP)
 *   onFrame = (frame) => {}       set by the bridge, called per received frame
 *   onClose = (error|null) => {}  set by the bridge
 *   close(): Promise<void>
 *
 * @param {_51cpu} cpu
 * @param {object} transport
 * @param {{mode?: "raw"|"buffered", prefetch?: Map<number, number>,
 *          waitMode?: "freeze"|"stretch", timeoutMs?: number,
 *          log?: boolean, onClose?: (error) => void}} [opts]
 */
function I2CBridge(cpu, transport, opts = {}) {
    this.cpu = cpu
    this.transport = transport
    this.mode = opts.mode || "raw"
    this.prefetch = opts.prefetch || new Map()
    this.waitMode = opts.waitMode || "freeze"
    this.timeoutMs = opts.timeoutMs || 1000
    this.log = !!opts.log
    this.onClose = opts.onClose || null
    this.freezeKey = "i2c-bridge"
    this.closed = false
    this.peerName = null       // from the HELLO reply
    this.peerProtoVersion = null

    this._seq = 0
    this._pending = new Map()  // seq -> op
    this._blocking = 0         // pending ops the bus waits for

    // buffered mode state
    this._wbuf = null          // write being collected: {sla, data[], noStart}
    this._xfer = null          // current read: {type: "prefetch"|"raw", ...}
    this._bridgeBusOpen = false // the bridge holds the real bus (START sent, no STOP)

    this.resetStats()
    transport.onFrame = (frame) => this._onFrame(frame)
    transport.onClose = (error) => this._closed(error)
}

I2CBridge.prototype.resetStats = function () {
    this.stats = {
        ops: 0, nacks: 0, errors: 0, timeouts: 0, rttSum: 0, rttMax: 0, lastRtt: 0,
        transfers: 0,       // 'T' frames
        deferredNacks: 0,   // buffered writes the real slave did not accept
        prefetchMismatch: 0 // firmware read another count than prefetched
    }
}

/** buffered mode needs a v2 bridge */
I2CBridge.prototype.supportsBuffered = function () {
    return this.peerProtoVersion !== null && this.peerProtoVersion >= 2
}

I2CBridge.prototype.setMode = function (mode) {
    // switch only between transfers: whatever is collected goes out first
    if (this._wbuf) this._flushWrite(true)
    this._xfer = null
    this.mode = mode
}

// ---- backend interface (called by i2c_bus.js) ------------------------------

I2CBridge.prototype.start = function (repeated) {
    if (this.mode !== "buffered") {
        this._send(I2C_BRIDGE_CMD.START, [repeated ? 1 : 0], false)
        return
    }
    // a repeated START ends the write collected so far, without STOP
    if (this._wbuf) this._flushWrite(false)
    this._xfer = null
}

I2CBridge.prototype.address = function (slaByte) {
    slaByte &= 0xFF
    if (this.mode !== "buffered") return this._send(I2C_BRIDGE_CMD.ADDR, [slaByte], true)

    const isRead = (slaByte & 1) === 1
    if (!isRead) {
        this._wbuf = { sla: slaByte, data: [], noStart: false }
        return this._doneOp(I2C_BRIDGE_STATUS.ACK) // optimistic
    }

    const n = this.prefetch.get(slaByte >> 1)
    if (n) {
        // the whole read in one go; it ends with STOP on the bridge
        const op = this._send(I2C_BRIDGE_CMD.TRANS, [I2C_BRIDGE_T_STOP, slaByte, n], true)
        this._bridgeBusOpen = false
        this._xfer = { type: "prefetch", op, n, idx: 0, addr7: slaByte >> 1 }
        return op // op.ack = the address was ACKed, op.data = the bytes
    }

    // no prefetch length: read byte by byte, like raw mode
    this._send(I2C_BRIDGE_CMD.START, [this._bridgeBusOpen ? 1 : 0], false)
    this._bridgeBusOpen = true
    this._xfer = { type: "raw" }
    return this._send(I2C_BRIDGE_CMD.ADDR, [slaByte], true)
}

I2CBridge.prototype.write = function (byte) {
    if (this.mode !== "buffered") return this._send(I2C_BRIDGE_CMD.WRITE, [byte & 0xFF], true)

    if (!this._wbuf) {
        console.warn("I2C bridge: write outside a write transfer")
        return this._doneOp(I2C_BRIDGE_STATUS.BUS_ERROR)
    }
    this._wbuf.data.push(byte & 0xFF)
    // very long writes go out in chunks; the next chunk continues without START
    if (this._wbuf.data.length >= I2C_BRIDGE_T_MAX_DATA) this._flushWrite(false, true)
    return this._doneOp(I2C_BRIDGE_STATUS.ACK) // optimistic
}

I2CBridge.prototype.read = function (aa) {
    if (this.mode !== "buffered") return this._send(I2C_BRIDGE_CMD.READ, [aa ? 1 : 0], true)

    const x = this._xfer
    if (x && x.type === "prefetch") {
        const i = x.idx++
        if (i < x.n) return this._doneOp(I2C_BRIDGE_STATUS.ACK, x.op.data ? x.op.data[i] : 0xFF)
        if (i === x.n) this._prefetchMismatch(x, "more")
        return this._doneOp(I2C_BRIDGE_STATUS.ACK, 0xFF)
    }
    if (x && x.type === "raw") return this._send(I2C_BRIDGE_CMD.READ, [aa ? 1 : 0], true)

    console.warn("I2C bridge: read outside a read transfer")
    return this._doneOp(I2C_BRIDGE_STATUS.BUS_ERROR, 0xFF)
}

I2CBridge.prototype.stop = function () {
    if (this.mode !== "buffered") {
        this._send(I2C_BRIDGE_CMD.STOP, [], false)
        return
    }
    if (this._wbuf) {
        this._flushWrite(true)
    } else if (this._xfer && this._xfer.type === "prefetch") {
        // (not when the slave NACKed: then the firmware got nothing to read,
        // or a local device on the same address answered instead)
        const x = this._xfer
        if (x.idx < x.n && x.op.ack) this._prefetchMismatch(x, "fewer")
        // the bridge sent STOP already
    } else if (this._bridgeBusOpen) {
        this._send(I2C_BRIDGE_CMD.STOP, [], false)
        this._bridgeBusOpen = false
    }
    this._xfer = null
}

I2CBridge.prototype.stall = function (op) {
    if (this.waitMode === "freeze" && !op.done) this.cpu.freeze(this.freezeKey)
}

// ---- control ---------------------------------------------------------------

I2CBridge.prototype.setWaitMode = function (mode) {
    this.waitMode = mode
    if (mode !== "freeze") this.cpu.unfreeze(this.freezeKey)
}

/** ask the bridge who it is; resolves to the op (op.status, op.name) */
I2CBridge.prototype.hello = function () {
    const op = this._send(I2C_BRIDGE_CMD.HELLO, [], true)
    return new Promise((resolve) => {
        if (op.done) resolve(op)
        else op.onDone = () => resolve(op)
    })
}

I2CBridge.prototype.close = async function () {
    if (this.closed) return
    if (this._wbuf) this._flushWrite(true)
    await this.transport.close() // ends in _closed() via transport.onClose
    this._closed(null)
}

// ---- internals -------------------------------------------------------------

const _i2cBridgeCmdNames = { 0x48: "H", 0x53: "S", 0x41: "A", 0x57: "W", 0x52: "R", 0x50: "P", 0x54: "T" }

/** an op that is already answered locally (buffered mode) */
I2CBridge.prototype._doneOp = function (status, byte) {
    return { done: true, status, ack: status === I2C_BRIDGE_STATUS.ACK, byte: byte === undefined ? 0xFF : byte & 0xFF, local: true }
}

/** send the collected write as a 'T' frame; nobody waits for the reply */
I2CBridge.prototype._flushWrite = function (stop, continueAfter = false) {
    const w = this._wbuf
    const flags = (stop ? I2C_BRIDGE_T_STOP : 0) | (w.noStart ? I2C_BRIDGE_T_NO_START : 0)
    const op = this._send(I2C_BRIDGE_CMD.TRANS, [flags, w.sla, 0, ...w.data], true, false)
    op.write = { sla: w.sla, data: w.data, noStart: w.noStart }
    this._bridgeBusOpen = !stop
    this._wbuf = continueAfter ? { sla: w.sla, data: [], noStart: true } : null
}

I2CBridge.prototype._prefetchMismatch = function (x, what) {
    this.stats.prefetchMismatch++
    console.warn(`I2C bridge: firmware read ${what} bytes from ${hex(x.addr7)} than the prefetch length ${x.n} (read ${x.idx})`)
}

I2CBridge.prototype._send = function (cmd, payload, expectReply, blocking = true) {
    this._seq = (this._seq + 1) & 0xFF
    const seq = this._seq
    let op

    if (expectReply) {
        op = { done: false, cmd, seq, status: null, ack: false, byte: 0xFF, t0: performance.now(), rtt: 0, timer: null, onDone: null, blocking }
        if (this.closed) {
            // nothing to talk to any more: fail at once instead of hanging the bus
            this._resolve(op, I2C_BRIDGE_STATUS.HOST_TIMEOUT)
            return op
        }
        this._pending.set(seq, op)
        if (blocking) this._blocking++
        this._armHead()
    }
    if (this.closed) return op

    const frame = Uint8Array.from([cmd, seq, ...payload])
    if (this.log) console.log(`I2C bridge > ${_i2cBridgeCmdNames[cmd] || hex(cmd)} [${getBytesInAsciiHex(frame, " ")}]`)
    this.transport.send(frame)
    return op
}

/**
 * The bridge answers strictly in order, so only the OLDEST outstanding op
 * is timed: a buffered write queued behind others must not time out while
 * it merely waits its turn. timeoutMs thus means "no progress for that long".
 */
I2CBridge.prototype._armHead = function () {
    const head = this._pending.values().next().value
    if (head && !head.timer && !this.closed) head.timer = setTimeout(() => this._timeout(head), this.timeoutMs)
}

I2CBridge.prototype._resolve = function (op, status, byte, extra) {
    if (op.done) return
    if (op.timer) clearTimeout(op.timer)
    if (this._pending.delete(op.seq) && op.blocking) this._blocking--
    this._armHead()

    op.status = status
    op.ack = status === I2C_BRIDGE_STATUS.ACK
    if (byte !== undefined) op.byte = byte & 0xFF
    if (extra) Object.assign(op, extra)
    op.rtt = performance.now() - op.t0
    op.done = true

    const st = this.stats
    st.ops++
    st.lastRtt = op.rtt
    st.rttSum += op.rtt
    if (op.rtt > st.rttMax) st.rttMax = op.rtt
    if (op.cmd === I2C_BRIDGE_CMD.TRANS) st.transfers++
    if (status === I2C_BRIDGE_STATUS.NACK) st.nacks++
    else if (status === I2C_BRIDGE_STATUS.HOST_TIMEOUT) st.timeouts++
    else if (status !== I2C_BRIDGE_STATUS.ACK) st.errors++

    // the CPU may run again once nothing it waits for is outstanding
    // (buffered writes in flight don't count)
    if (this._blocking === 0) this.cpu.unfreeze(this.freezeKey)
    if (op.onDone) op.onDone(op)
}

I2CBridge.prototype._timeout = function (op) {
    console.warn(`I2C bridge: no reply to '${_i2cBridgeCmdNames[op.cmd]}' seq ${op.seq} within ${this.timeoutMs} ms - treated as NACK / 0xFF`)
    this._resolve(op, I2C_BRIDGE_STATUS.HOST_TIMEOUT, 0xFF)
    if (op.write) this._deferredFailure(op)
}

/** a buffered write that the real bus did not take as the firmware was told */
I2CBridge.prototype._deferredFailure = function (op) {
    this.stats.deferredNacks++
    const w = op.write
    const where = op.failedAt === 0 ? "address" : op.failedAt !== undefined ? `data byte ${op.failedAt}` : "transfer"
    console.warn(`I2C bridge: buffered write to ${hex(w.sla >> 1)} [${getBytesInAsciiHex(w.data, " ")}] ` +
        `failed at ${where}: ${i2cBridgeStatusText(op.status)} - the firmware was told ACK`)
}

I2CBridge.prototype._onFrame = function (frame) {
    if (frame.length < 2) {
        console.warn("I2C bridge: runt frame", frame)
        return
    }
    const cmd = frame[0]

    if (cmd === I2C_BRIDGE_CMD.LOG) {
        console.log("I2C bridge (peer): " + _i2cBridgeAscii(frame, 2))
        return
    }
    if (cmd === I2C_BRIDGE_CMD.ERROR) {
        console.warn(`I2C bridge (peer) error 0x${hex(frame[2] || 0, 2, false)}: ${_i2cBridgeAscii(frame, 3)}`)
        return
    }

    const seq = frame[1]
    const op = this._pending.get(seq)
    if (!op || (op.cmd | I2C_BRIDGE_REPLY) !== cmd) {
        // e.g. a late answer after a host timeout
        console.warn(`I2C bridge: unexpected frame [${getBytesInAsciiHex(frame, " ")}]`)
        return
    }
    const status = frame.length > 2 ? frame[2] : I2C_BRIDGE_STATUS.UNKNOWN_CMD

    if (this.log) {
        const extra = op.cmd === I2C_BRIDGE_CMD.READ ? " " + hex(frame[3] ?? 0xFF)
            : op.cmd === I2C_BRIDGE_CMD.TRANS ? ` at ${hex(frame[3] ?? 0xFF)} [${getBytesInAsciiHex(frame.slice(4), " ")}]` : ""
        console.log(`I2C bridge < ${String.fromCharCode(cmd)} ${i2cBridgeStatusText(status)}${extra} (${(performance.now() - op.t0).toFixed(2)} ms)`)
    }

    switch (op.cmd) {
        case I2C_BRIDGE_CMD.READ:
            this._resolve(op, status, frame.length > 3 ? frame[3] : 0xFF)
            break
        case I2C_BRIDGE_CMD.HELLO:
            this.peerProtoVersion = frame[3] ?? null
            this.peerName = _i2cBridgeAscii(frame, 4)
            this._resolve(op, status, undefined, { protoVersion: this.peerProtoVersion, name: this.peerName })
            break
        case I2C_BRIDGE_CMD.TRANS: {
            const failedAt = frame.length > 3 ? frame[3] : 0
            // for a prefetch read the bus only cares whether the address was ACKed
            this._resolve(op, status, undefined, { failedAt, data: Array.from(frame.slice(4)), ack: failedAt !== 0 && status !== I2C_BRIDGE_STATUS.UNKNOWN_CMD })
            if (op.write && status !== I2C_BRIDGE_STATUS.ACK) this._deferredFailure(op)
            break
        }
        default:
            this._resolve(op, status)
    }
}

I2CBridge.prototype._closed = function (error) {
    if (this.closed) return
    this.closed = true
    // fail whatever is outstanding so the simulated bus never hangs
    for (const op of [...this._pending.values()]) this._resolve(op, I2C_BRIDGE_STATUS.HOST_TIMEOUT, 0xFF)
    this._wbuf = null
    this._xfer = null
    this.cpu.unfreeze(this.freezeKey)
    if (this.onClose) this.onClose(error || null)
}

function _i2cBridgeAscii(frame, from) {
    let s = ""
    for (let i = from; i < frame.length; i++) s += String.fromCharCode(frame[i])
    return s
}

// =============================================================================
// Transports
// =============================================================================

/**
 * SLIP over an opened WebSerial port (the Pico's USB CDC; the baud rate is
 * ignored by USB CDC but matters for a real UART link).
 */
function WebSerialSlipTransport(port) {
    this.port = port
    this.onFrame = null
    this.onClose = null
    this.rxBytes = 0
    this.txBytes = 0
    this._stopped = false
    this._closeReported = false
    this._writer = port.writable.getWriter()
    this._reader = port.readable.getReader()
    this._decoder = new SlipDecoder((frame) => { if (this.onFrame) this.onFrame(frame) },
        { onError: (msg) => console.warn("I2C bridge: " + msg) })

    // frames sent within the same JS task (START + SLA) go out in one write
    this._txPending = []
    this._txFlushQueued = false

    this._readLoop = (async () => {
        try {
            while (!this._stopped) {
                const { value, done } = await this._reader.read()
                if (done) break
                if (value && value.length) {
                    this.rxBytes += value.length
                    this._decoder.push(value)
                }
            }
        } catch (e) {
            if (!this._stopped) return e
        }
        return null
    })()
    this._readLoop.then((error) => { if (!this._stopped || error) this._finish(error) })
}

WebSerialSlipTransport.prototype.send = function (frame) {
    if (this._stopped) return
    for (const b of slipEncode(frame)) this._txPending.push(b)
    if (!this._txFlushQueued) {
        this._txFlushQueued = true
        queueMicrotask(() => this._flush())
    }
}

WebSerialSlipTransport.prototype._flush = function () {
    this._txFlushQueued = false
    if (this._stopped || this._txPending.length === 0) { this._txPending = []; return }
    const chunk = Uint8Array.from(this._txPending)
    this._txPending = []
    this.txBytes += chunk.length
    this._writer.write(chunk).catch((e) => this._finish(e))
}

WebSerialSlipTransport.prototype._finish = async function (error) {
    if (this._closeReported) return
    this._closeReported = true
    this._stopped = true
    try { await this._reader.cancel() } catch (e) { /* ignore */ }
    await this._readLoop
    try { this._reader.releaseLock() } catch (e) { /* ignore */ }
    try { await this._writer.close() } catch (e) { /* ignore */ }
    try { this._writer.releaseLock() } catch (e) { /* ignore */ }
    try { await this.port.close() } catch (e) { /* ignore */ }
    if (this.onClose) this.onClose(error || null)
}

WebSerialSlipTransport.prototype.close = function () {
    return this._finish(null)
}

/**
 * A pretend bridge for testing without hardware: behaves like the Pico
 * firmware (protocol v2), with a configurable round-trip latency, and
 * drives a set of I2CDevice objects as "the real bus". Frames go through
 * SLIP both ways.
 *
 * Handing it the simulator's own local devices (route "all") makes a
 * loopback: the firmware talks to the same simulated front panel as
 * usual, only now through the full bridge path with USB-like latency.
 * Clock stretching (device.holdSCL) is honoured, like on a real bus.
 *
 * @param {Map<number, object>} devices  7-bit address -> I2CDevice
 * @param {{latencyMs?: number, name?: string}} [opts]
 */
function MockI2CBridgeTransport(devices, opts = {}) {
    this.devices = devices
    this.latencyMs = opts.latencyMs ?? 1
    this.name = opts.name || "mock bridge"
    this.onFrame = null
    this.onClose = null
    this.rxBytes = 0
    this.txBytes = 0
    this._closed = false
    this._active = null     // addressed device on the "real" bus
    this._open = false      // START sent, no STOP yet
    this._queue = Promise.resolve()

    // host -> mock (decoded on the "Pico side") and mock -> host
    this._peerDecoder = new SlipDecoder((frame) => {
        this._queue = this._queue.then(() => this._handle(frame))
    })
    this._hostDecoder = new SlipDecoder((frame) => { if (!this._closed && this.onFrame) this.onFrame(frame) })
}

MockI2CBridgeTransport.prototype.send = function (frame) {
    if (this._closed) return
    const bytes = slipEncode(frame)
    this.txBytes += bytes.length
    this._peerDecoder.push(bytes)
}

MockI2CBridgeTransport.prototype._reply = function (frame) {
    if (this._closed) return
    const bytes = slipEncode(frame)
    this.rxBytes += bytes.length
    this._hostDecoder.push(bytes)
}

MockI2CBridgeTransport.prototype._sleep = function (ms) {
    return new Promise((resolve) => setTimeout(resolve, ms))
}

/** clock stretching on the pretend bus: wait while the slave holds SCL */
MockI2CBridgeTransport.prototype._waitSCL = async function (dev, type) {
    while (!this._closed && dev && dev.holdSCL && dev.holdSCL(type)) await this._sleep(5)
}

MockI2CBridgeTransport.prototype._stop = function () {
    if (this._active && this._active.stop) this._active.stop()
    this._active = null
    this._open = false
}

MockI2CBridgeTransport.prototype._handle = async function (frame) {
    if (this._closed) return
    const C = I2C_BRIDGE_CMD, S = I2C_BRIDGE_STATUS
    const cmd = frame[0], seq = frame[1], arg = frame[2]
    const reply = async (...rest) => {
        await this._sleep(this.latencyMs)
        this._reply(Uint8Array.from([cmd | I2C_BRIDGE_REPLY, seq, ...rest]))
    }

    switch (cmd) {
        case C.HELLO: {
            const name = Array.from(this.name, (ch) => ch.charCodeAt(0) & 0x7F)
            return reply(S.ACK, I2C_BRIDGE_PROTO_VERSION, ...name)
        }
        case C.START:
            this._open = true
            return // the address follows
        case C.ADDR: {
            if (!this._open) return reply(S.BUS_ERROR)
            const dev = this.devices.get((arg >> 1) & 0x7F)
            await this._waitSCL(dev, "address")
            const ack = dev ? !!dev.start((arg & 1) === 1) : false
            this._active = ack ? dev : null
            return reply(ack ? S.ACK : S.NACK)
        }
        case C.WRITE: {
            const dev = this._active
            await this._waitSCL(dev, "tx")
            const ack = dev ? !!dev.write(arg) : false
            return reply(ack ? S.ACK : S.NACK)
        }
        case C.READ: {
            const dev = this._active
            await this._waitSCL(dev, "rx")
            // nobody drives SDA -> pull-ups read as 0xFF
            const byte = dev ? (dev.read() ?? 0xFF) & 0xFF : 0xFF
            return reply(S.ACK, byte)
        }
        case C.STOP:
            this._stop()
            return
        case C.TRANS: {
            const flags = frame[2], sla = frame[3], n = frame[4]
            const data = frame.slice(5)
            let status = S.ACK, failedAt = 0xFF
            const read = []

            if (!(flags & I2C_BRIDGE_T_NO_START)) {
                this._open = true
                const dev = this.devices.get((sla >> 1) & 0x7F)
                await this._waitSCL(dev, "address")
                const ack = dev ? !!dev.start((sla & 1) === 1) : false
                this._active = ack ? dev : null
                if (!ack) { status = S.NACK; failedAt = 0 }
            } else if (!this._open) {
                status = S.BUS_ERROR; failedAt = 0
            }
            const dev = this._active
            if (status === S.ACK) {
                if (sla & 1) {
                    for (let i = 0; i < n; i++) {
                        await this._waitSCL(dev, "rx")
                        read.push((dev.read() ?? 0xFF) & 0xFF)
                    }
                } else {
                    for (let i = 0; i < data.length; i++) {
                        await this._waitSCL(dev, "tx")
                        if (!dev.write(data[i])) { status = S.NACK; failedAt = i + 1; break }
                    }
                }
            }
            if ((flags & I2C_BRIDGE_T_STOP) || status !== S.ACK) this._stop()
            while ((sla & 1) && read.length < n) read.push(0xFF)
            return reply(status, failedAt, ...read)
        }
        default:
            return reply(S.UNKNOWN_CMD)
    }
}

MockI2CBridgeTransport.prototype.close = async function () {
    if (this._closed) return
    this._closed = true
    if (this.onClose) this.onClose(null)
}

if (typeof module !== "undefined" && module.exports) {
    module.exports = {
        I2CBridge, WebSerialSlipTransport, MockI2CBridgeTransport, i2cBridgeParsePrefetch,
        I2C_BRIDGE_CMD, I2C_BRIDGE_STATUS, I2C_BRIDGE_PROTO_VERSION, i2cBridgeStatusText,
    }
}
