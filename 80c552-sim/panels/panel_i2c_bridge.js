// ------------------------------------------------------------
// I2C bridge panel: connects the simulated I2C bus to a real bus
// through a USB bridge (Pico, WebSerial + SLIP) or to a mock bridge
// for testing without hardware. See 80c552/i2c_bridge.js.
// ------------------------------------------------------------

window.app.sim = window.app.sim ? window.app.sim : {};
window.app.sim.i2cBridge = null; // the live I2CBridge while connected

function append_i2c_bridge_ui(container) {
    const box = appendDiv(container, "i2c-bridge");
    box.style.border = "1px solid #888";
    box.style.padding = "4px";
    box.style.marginTop = "6px";
    box.style.fontSize = "11px";

    appendNewElement(box, "div", {textContent: "I2C bridge", styles: {fontWeight: "bold", marginBottom: "2px"}});

    const row = (label, title) => {
        const r = appendDiv(box, "row");
        appendNewElement(r, "span", {textContent: label, title: title || "", styles: {minWidth: "62px", display: "inline-block"}});
        return r;
    };
    const select = (parent, options, title) => {
        const sel = appendNewElement(parent, "select", {title: title || ""});
        for (const [value, text] of options) appendNewElement(sel, "option", {value, textContent: text});
        return sel;
    };

    const transportSel = select(row("transport"), [
        ["webserial", "WebSerial (Pico bridge / panel direct link)"],
        ["mock", "mock loopback"],
    ], "mock loopback: a pretend bridge driving the simulator's own local devices as 'the real bus' (use route 'all addresses')");

    const latencyRow = row("latency ms", "round-trip latency of the mock bridge");
    const latencyInput = appendNewElement(latencyRow, "input", {type: "number", value: "2", min: "0", step: "1", styles: {width: "50px"}});

    const modeSel = select(row("mode"), [
        ["buffered", "buffered (T, protocol v2)"],
        ["raw", "raw (byte by byte)"],
    ], "buffered: a write is collected START..STOP and sent as one frame; the firmware gets ACK at once, the real result is checked afterwards (deferred NACKs are logged). Reads use the prefetch lengths below, other addresses go raw.\nraw: every byte is a round trip, the firmware sees the real ACK/NACK of each byte.");

    const prefetchTip =
        "Prefetch (buffered mode only): read these addresses in ONE round trip.\n" +
        "\n" +
        "Format: hex address:byte count, comma separated, e.g. 08:2, 50:16\n" +
        "\n" +
        "Reads can't be collected like writes - the firmware decides byte by byte whether it wants another one. " +
        "Without prefetch every read byte is its own USB round trip. " +
        "With 08:2, addressing 0x08 for reading makes the bridge read 2 bytes + STOP at once; " +
        "the firmware's reads are then served from that answer.\n" +
        "\n" +
        "Only for devices that are ALWAYS read with that length (the front panel: 2 bytes). " +
        "If the firmware reads more, it gets 0xFF; if it reads fewer, the real device has still been read in full " +
        "(e.g. the panel's button latch cleared). Both are logged and counted as 'prefetch mismatch'.\n" +
        "Addresses not listed are read byte by byte (raw).";
    const prefetchRow = row("prefetch", prefetchTip);
    const prefetchInput = appendNewElement(prefetchRow, "input", {type: "text", value: "08:2", title: prefetchTip, styles: {width: "90px"}});

    const waitSel = select(row("wait", "what the simulated firmware sees while a byte waits for the bridge"), [
        ["freeze", "freeze (sim time stops)"],
        ["stretch", "stretch (SCL held, time runs)"],
    ], "freeze: CPU frozen until the answer arrives - the bridge is invisible to the firmware.\nstretch: CPU keeps running - the firmware sees a slave that clock-stretches for the round-trip time.");

    const routeSel = select(row("route"), [
        ["all", "all addresses"],
        ["unclaimed", "only without local device"],
    ], "all: every address goes to the bridge; a local device on the same address (the simulated front panel) stays on the bus too: it sees every write and read, its button bits are ORed into what the firmware reads, and it answers alone if the real side NACKs.\nonly without local device: local devices (e.g. the front panel on 0x08) answer only locally.");

    const timeoutRow = row("timeout ms", "no answer within this time -> the byte is treated as NACK / 0xFF, so the simulated bus never hangs");
    const timeoutInput = appendNewElement(timeoutRow, "input", {type: "number", value: "1000", min: "10", step: "10", styles: {width: "60px"}});

    let logTraffic = false;
    appendCheckBoxWithLabel(box, {label: "log traffic to console ", tooltip: "log every frame (slows things down)", state: false},
        (checked) => { logTraffic = checked; if (window.app.sim.i2cBridge) window.app.sim.i2cBridge.log = checked; });

    const btnRow = appendDiv(box, "row");
    const btn = appendButton(btnRow, "Connect");
    const btnResetStats = appendButton(btnRow, "Reset stats");
    const status = appendNewElement(box, "div", {textContent: "not connected", styles: {whiteSpace: "pre-line"}});

    const updateTransportUi = () => {
        latencyRow.style.display = transportSel.value === "mock" ? "" : "none";
        prefetchRow.style.display = modeSel.value === "buffered" ? "" : "none";
    };
    const parsePrefetch = () => {
        try {
            const map = i2cBridgeParsePrefetch(prefetchInput.value);
            prefetchInput.style.outline = "";
            prefetchInput.title = prefetchTip;
            return map;
        } catch (e) {
            prefetchInput.style.outline = "1px solid red";
            prefetchInput.title = e.message + "\n\n" + prefetchTip;
            return null;
        }
    };
    const effectiveMode = (bridge) => (modeSel.value === "buffered" && !bridge.supportsBuffered()) ? "raw" : modeSel.value;
    modeSel.onchange = () => {
        updateTransportUi();
        const bridge = window.app.sim.i2cBridge;
        if (bridge && bridge.peerProtoVersion !== null) bridge.setMode(effectiveMode(bridge));
    };
    prefetchInput.onchange = () => {
        const map = parsePrefetch();
        if (map && window.app.sim.i2cBridge) window.app.sim.i2cBridge.prefetch = map;
    };
    transportSel.onchange = updateTransportUi;
    updateTransportUi();

    // the local devices always stay on the bus next to the external ones -
    // except with the mock loopback, whose "real bus" IS the local devices
    const busOptions = () => {
        const bridge = window.app.sim.i2cBridge;
        const mock = bridge && bridge.transport instanceof MockI2CBridgeTransport;
        return {route: routeSel.value, mirrorLocal: !mock};
    };
    function applyBusOptions() {
        if (window.app.sim.i2cBridge) i2cBus.setExternal(window.app.sim.i2cBridge, busOptions());
    }
    routeSel.onchange = applyBusOptions;
    waitSel.onchange = () => { if (window.app.sim.i2cBridge) window.app.sim.i2cBridge.setWaitMode(waitSel.value); };
    timeoutInput.onchange = () => { if (window.app.sim.i2cBridge) window.app.sim.i2cBridge.timeoutMs = Math.max(10, parseInt(timeoutInput.value) || 1000); };
    latencyInput.onchange = () => {
        const bridge = window.app.sim.i2cBridge;
        if (bridge && bridge.transport instanceof MockI2CBridgeTransport) bridge.transport.latencyMs = Math.max(0, parseFloat(latencyInput.value) || 0);
    };
    btnResetStats.onclick = () => { if (window.app.sim.i2cBridge) window.app.sim.i2cBridge.resetStats(); };

    let peerText = "";
    let statusTimer = null;
    const updateStatus = () => {
        const bridge = window.app.sim.i2cBridge;
        if (!bridge) return;
        const st = bridge.stats;
        const avg = st.ops ? (st.rttSum / st.ops).toFixed(2) : "-";
        const buffered = bridge.mode === "buffered";
        status.textContent =
            `connected: ${peerText}\n` +
            `mode ${bridge.mode}${modeSel.value === "buffered" && !buffered ? " (bridge is v1: no buffered mode)" : ""}\n` +
            `ops ${st.ops}  nack ${st.nacks}  err ${st.errors}  timeout ${st.timeouts}\n` +
            (buffered ? `T ${st.transfers}  deferred NACK ${st.deferredNacks}  prefetch mismatch ${st.prefetchMismatch}\n` : "") +
            `rtt avg ${avg} / max ${st.rttMax.toFixed(2)} ms` +
            (cpu.isFrozen() ? "\nCPU FROZEN (waiting for bridge)" : "");
    };

    const setConnectedUi = (connected) => {
        btn.textContent = connected ? "Disconnect" : "Connect";
        transportSel.disabled = connected;
        if (connected) {
            statusTimer = setInterval(updateStatus, 250);
        } else if (statusTimer) {
            clearInterval(statusTimer);
            statusTimer = null;
        }
    };

    const onBridgeClosed = (err) => {
        i2cBus.clearExternal();
        window.app.sim.i2cBridge = null;
        setConnectedUi(false);
        status.textContent = err ? ("disconnected (error: " + err.message + ")") : "not connected";
        if (err) console.warn("I2C bridge closed with error", err);
        else console.log("I2C bridge closed");
    };

    if (!("serial" in navigator)) {
        // mock still works
        transportSel.querySelector('option[value="webserial"]').disabled = true;
        transportSel.value = "mock";
        updateTransportUi();
    }

    btn.onclick = async () => {
        if (window.app.sim.i2cBridge) {
            btn.disabled = true;
            await window.app.sim.i2cBridge.close();
            btn.disabled = false;
            return;
        }

        let transport;
        if (transportSel.value === "mock") {
            // the local devices as they are now = the pretend real bus
            transport = new MockI2CBridgeTransport(new Map(i2cBus.devices), {latencyMs: Math.max(0, parseFloat(latencyInput.value) || 0)});
            peerText = "mock loopback";
        } else {
            let port;
            try {
                port = await navigator.serial.requestPort();
            } catch (e) {
                return; // picker cancelled
            }
            try {
                // baud is ignored by USB CDC, relevant only for a real UART link
                await port.open({baudRate: 115200, dataBits: 8, stopBits: 1, parity: "none", flowControl: "none"});
            } catch (e) {
                status.textContent = "open failed: " + e.message;
                console.error("I2C bridge: WebSerial open failed", e);
                return;
            }
            // DTR tells the bridge firmware a host is attached; when it drops
            // (port closed) the firmware releases a bus left open
            try { await port.setSignals({dataTerminalReady: true}); } catch (e) { /* not supported */ }
            transport = new WebSerialSlipTransport(port);
            const info = port.getInfo ? port.getInfo() : {};
            peerText = info.usbVendorId !== undefined ? `USB ${hex(info.usbVendorId, 4)}:${hex(info.usbProductId, 4)}` : "serial port";
        }

        const bridge = new I2CBridge(cpu, transport, {
            mode: "raw", // until HELLO tells what the bridge supports
            prefetch: parsePrefetch() || new Map(),
            waitMode: waitSel.value,
            timeoutMs: Math.max(10, parseInt(timeoutInput.value) || 1000),
            log: logTraffic,
            onClose: onBridgeClosed,
        });
        window.app.sim.i2cBridge = bridge;
        setConnectedUi(true);
        status.textContent = "connected: " + peerText + " - waiting for HELLO...";

        // A board that resets when the port opens (Arduino Nano: DTR -> reset,
        // e.g. the avr_front_panel direct link) is in its bootloader for a
        // second or two - keep asking.
        let hello = null;
        for (let attempt = 1; attempt <= 5 && !bridge.closed; attempt++) {
            hello = await bridge.hello();
            if (hello.status === I2C_BRIDGE_STATUS.ACK) break;
            status.textContent = `connected: ${peerText} - no HELLO answer yet (try ${attempt}/5)...`;
        }
        if (bridge.closed) return;
        if (hello.status === I2C_BRIDGE_STATUS.ACK) {
            peerText += ` - "${hello.name}" proto v${hello.protoVersion}`;
            if (hello.protoVersion !== I2C_BRIDGE_PROTO_VERSION)
                console.warn(`I2C bridge: peer speaks protocol v${hello.protoVersion}, simulator v${I2C_BRIDGE_PROTO_VERSION}`);
        } else {
            peerText += ` - no HELLO answer (${i2cBridgeStatusText(hello.status)})`;
        }
        bridge.setMode(effectiveMode(bridge));
        bridge.resetStats(); // don't count the HELLO
        // only now is the bus routed to the bridge
        i2cBus.setExternal(bridge, busOptions());
        updateStatus();
        console.log("I2C bridge connected: " + peerText);
    };
}
