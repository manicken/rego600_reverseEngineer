/**
 * XramWriteForm - read / write XRAM (the 62256 SRAM) by hand.
 *
 * Address: XRAM address in hex, or a system register index
 * (XRAM = 0x12EC + 2 * index, as in the REGO600 UART protocol).
 * Size: byte, word (big endian, as the REGO firmware stores 16-bit values)
 * or a list of hex bytes ("12 34 AB").
 * Value: byte/word as hex (0x...) or decimal, negative words allowed.
 *
 * Writes go straight into the SRAM array, so they do not show up in the
 * read/write use maps (those show what the firmware itself touches).
 */
class XramWriteForm extends AppWindow {

    static SYSREG_BASE = 0x12EC;

    static OpenSingleton() {
        let win = AppWindows.Singletons[XramWriteForm.TYPE];
        // older saved window states do not contain this window yet
        if (!win) win = new XramWriteForm().setStates({ width: 380, height: 260 });
        win.open();
        return win;
    }

    constructor() {
        super({ title: "XRAM Write", singleton: true, resizable: true });
        this.#initContent();
    }

    #initContent() {
        const content = createNewElement("div", { styles: { display: "flex", flexDirection: "column", gap: "6px", padding: "8px" } });
        const row = () => createNewElement("div", { styles: { display: "flex", gap: "6px", alignItems: "center" } });
        const label = (text) => createNewElement("span", { textContent: text, styles: { width: "70px" } });

        // address
        const r1 = row();
        this.addrType_el = createNewElement("select");
        for (const [v, t] of [["xram", "XRAM (hex)"], ["sysreg", "Sysreg (hex)"]]) {
            this.addrType_el.appendChild(createNewElement("option", { value: v, textContent: t }));
        }
        this.addr_el = createNewElement("input", { type: "text", value: "0x1700", styles: { width: "80px" } });
        r1.append(label("Address"), this.addr_el, this.addrType_el);

        // size
        const r2 = row();
        this.size_el = createNewElement("select");
        for (const [v, t] of [["byte", "byte"], ["word", "word (big endian)"], ["bytes", "bytes (hex list)"]]) {
            this.size_el.appendChild(createNewElement("option", { value: v, textContent: t }));
        }
        this.size_el.value = "word";
        r2.append(label("Size"), this.size_el);

        // value
        const r3 = row();
        this.value_el = createNewElement("input", { type: "text", value: "", placeholder: "0x00C8, 200, -15 or 12 34 AB", styles: { flex: "1" } });
        r3.append(label("Value"), this.value_el);

        // buttons
        const r4 = row();
        const readBtn = createNewElement("button", { textContent: "Read", onclick: () => this.#read() });
        const writeBtn = createNewElement("button", { textContent: "Write", onclick: () => this.#write() });
        r4.append(label(""), readBtn, writeBtn);

        this.status_el = createNewElement("div", { styles: { fontFamily: "monospace", whiteSpace: "pre-wrap", minHeight: "2.6em" } });

        this.addr_el.addEventListener("keydown", (e) => { if (e.key === "Enter") this.#read(); });
        this.value_el.addEventListener("keydown", (e) => { if (e.key === "Enter") this.#write(); });

        content.append(r1, r2, r3, r4, this.status_el);
        this.setBody(content);
    }

    #sram() { return window.app?.cpu?.bus?.sram ?? cpu.bus.sram; }

    #status(text, isError = false) {
        this.status_el.textContent = text;
        this.status_el.style.color = isError ? "#e55" : "";
    }

    /** hex with or without 0x */
    static #parseHex(text) {
        const t = text.trim().replace(/^0x/i, "");
        if (!/^[0-9a-f]+$/i.test(t)) return NaN;
        return parseInt(t, 16);
    }

    #address() {
        const n = XramWriteForm.#parseHex(this.addr_el.value);
        if (isNaN(n)) throw new Error("bad address");
        const addr = this.addrType_el.value === "sysreg" ? XramWriteForm.SYSREG_BASE + 2 * n : n;
        if (addr < 0 || addr >= this.#sram().size) throw new Error(`address ${hex(addr, 4)} outside XRAM (0x0000-${hex(this.#sram().size - 1, 4)})`);
        return addr;
    }

    /** bytes to write, from the value field and the size */
    #bytes() {
        const text = this.value_el.value.trim();
        const size = this.size_el.value;
        if (size === "bytes") {
            const parts = text.split(/[\s,]+/).filter(p => p.length);
            if (!parts.length) throw new Error("no bytes given");
            return parts.map(p => {
                const b = XramWriteForm.#parseHex(p);
                if (isNaN(b) || b > 0xFF) throw new Error(`bad byte "${p}"`);
                return b;
            });
        }
        const neg = text.startsWith("-");
        const body = neg ? text.slice(1) : text;
        const mag = /^0x[0-9a-f]+$/i.test(body) ? parseInt(body, 16) : /^[0-9]+$/.test(body) ? parseInt(body, 10) : NaN;
        if (isNaN(mag)) throw new Error("bad value (hex needs 0x, otherwise decimal)");
        const v = neg ? -mag : mag;
        if (size === "byte") {
            if (v < -128 || v > 0xFF) throw new Error("byte value out of range (-128..255)");
            return [v & 0xFF];
        }
        if (v < -32768 || v > 0xFFFF) throw new Error("word value out of range (-32768..65535)");
        return [(v >> 8) & 0xFF, v & 0xFF];
    }

    #describe(addr, count) {
        const mem = this.#sram().mem;
        const bytes = Array.from(mem.slice(addr, addr + count));
        let text = `${hex(addr, 4)}: ${bytes.map(b => hex(b, 2, false)).join(" ")}`;
        if (count === 2) {
            const w = (bytes[0] << 8) | bytes[1];
            text += `   word ${hex(w, 4)} = ${w} / ${w > 0x7FFF ? w - 0x10000 : w}`;
        } else if (count === 1) {
            text += `   = ${bytes[0]} / ${bytes[0] > 0x7F ? bytes[0] - 0x100 : bytes[0]}`;
        }
        if (addr >= XramWriteForm.SYSREG_BASE && ((addr - XramWriteForm.SYSREG_BASE) & 1) === 0) {
            text += `\nsysreg ${hex((addr - XramWriteForm.SYSREG_BASE) / 2, 4)}`;
        }
        return text;
    }

    #read() {
        try {
            const addr = this.#address();
            const size = this.size_el.value;
            const count = size === "byte" ? 1 : size === "word" ? 2 : 8;
            const n = Math.min(count, this.#sram().size - addr);
            const mem = this.#sram().mem;
            if (size === "bytes") {
                this.value_el.value = Array.from(mem.slice(addr, addr + n)).map(b => hex(b, 2, false)).join(" ");
            } else if (size === "word") {
                this.value_el.value = hex((mem[addr] << 8) | mem[addr + 1], 4);
            } else {
                this.value_el.value = hex(mem[addr], 2);
            }
            this.#status(this.#describe(addr, n));
        } catch (e) {
            this.#status(e.message, true);
        }
    }

    #write() {
        try {
            const addr = this.#address();
            const bytes = this.#bytes();
            if (addr + bytes.length > this.#sram().size) throw new Error("write runs past the end of XRAM");
            const mem = this.#sram().mem;
            bytes.forEach((b, i) => { mem[addr + i] = b; });
            this.#status("written\n" + this.#describe(addr, bytes.length));
            if (typeof render_XRAM_windows === "function") render_XRAM_windows();
        } catch (e) {
            this.#status(e.message, true);
        }
    }
}
