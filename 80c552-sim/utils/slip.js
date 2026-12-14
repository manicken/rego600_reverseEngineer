/**
 * slip.js - SLIP framing (RFC 1055) for byte streams such as WebSerial.
 *
 *   END     0xC0  frame delimiter
 *   ESC     0xDB  escape
 *   ESC_END 0xDC  (ESC ESC_END = data byte 0xC0)
 *   ESC_ESC 0xDD  (ESC ESC_ESC = data byte 0xDB)
 *
 * The encoder emits END both before and after each frame: the leading END
 * flushes any line noise in the receiver, empty frames are ignored on decode.
 */

const SLIP = { END: 0xC0, ESC: 0xDB, ESC_END: 0xDC, ESC_ESC: 0xDD }

/**
 * @param {ArrayLike<number>} frame
 * @returns {number[]} encoded bytes, END...END
 */
function slipEncode(frame) {
    const out = [SLIP.END]
    for (let i = 0; i < frame.length; i++) {
        const b = frame[i] & 0xFF
        if (b === SLIP.END) out.push(SLIP.ESC, SLIP.ESC_END)
        else if (b === SLIP.ESC) out.push(SLIP.ESC, SLIP.ESC_ESC)
        else out.push(b)
    }
    out.push(SLIP.END)
    return out
}

/**
 * Streaming decoder: feed it chunks as they arrive, it calls onFrame with
 * every complete, non-empty frame (Uint8Array).
 *
 * @param {(frame: Uint8Array) => void} onFrame
 * @param {{maxFrame?: number, onError?: (msg: string) => void}} [opts]
 */
function SlipDecoder(onFrame, opts = {}) {
    this.onFrame = onFrame
    this.maxFrame = opts.maxFrame || 1024
    this.onError = opts.onError || null
    this._buf = []
    this._esc = false
    this._overflow = false
}

SlipDecoder.prototype.push = function (chunk) {
    for (let i = 0; i < chunk.length; i++) {
        let b = chunk[i] & 0xFF

        if (b === SLIP.END) {
            if (this._buf.length && !this._overflow) this.onFrame(Uint8Array.from(this._buf))
            this._buf = []
            this._esc = false
            this._overflow = false
            continue
        }

        if (this._esc) {
            this._esc = false
            if (b === SLIP.ESC_END) b = SLIP.END
            else if (b === SLIP.ESC_ESC) b = SLIP.ESC
            else if (this.onError) this.onError("SLIP: invalid escape 0x" + b.toString(16))
        } else if (b === SLIP.ESC) {
            this._esc = true
            continue
        }

        if (this._buf.length >= this.maxFrame) {
            if (!this._overflow && this.onError) this.onError("SLIP: frame too long, dropped")
            this._overflow = true
            continue
        }
        this._buf.push(b)
    }
}

SlipDecoder.prototype.reset = function () {
    this._buf = []
    this._esc = false
    this._overflow = false
}

if (typeof module !== "undefined" && module.exports) {
    module.exports = { SLIP, slipEncode, SlipDecoder }
}
