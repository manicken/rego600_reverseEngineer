// Kor samma ROM i js51 och jamfor med spåret fran tb, instruktion for instruktion.
//   node compare.js JS51-MAPP ROM.bin TRACE.bin
const fs = require('fs'), path = require('path'), vm = require('vm');
const [dir, romf, trf] = process.argv.slice(2);
const src = ['51vm_core','51vm_ctl','51vm_opcode_decoder','51vm_operand','51vm_operation','51vm_peripheral']
  .map(f => fs.readFileSync(path.join(dir, f + '.js'), 'utf8')).join('\n\n') + '\n;this.C=_51cpu;this.ports=get_ports;this.Reg=reg';
const ctx = { console }; vm.createContext(ctx); vm.runInContext(src, ctx);
const P = ctx.C.prototype;

// --- Avvikelser fran databladet som rattas bara i jamforelsen (js51 ror vi inte)
if (!process.env.RAW) {
  P.get_ROM = function (a) { return this.IDATA[a & 0xFFFF]; };          // PC och A+DPTR slar runt vid 64K
  P.op_pop = function (cell) {                                         // POP SP: SP minskas fore skrivningen
    const v = this.get_iram_cell(this.SP.get()).get(); this.SP.dec(); cell.set(v); return this;
  };
  const d0 = P.__execute_decode_C0_CF;
  P.__execute_decode_C0_CF = function (op) {                           // PUSH SP: SP okas fore lasningen
    if (op.value !== 0xC0) return d0.call(this, op);
    const c = this.fetch_direct(); const sp = this.SP.inc().get(); this.get_iram_cell(sp).set(c.get());
  };
  const fo = P.fetch_opcode;                                           // MOVX @Ri: P2 ar hog adressbyte
  P.fetch_opcode = function () {
    const o = fo.call(this), me = this, g = o.get_Ri;
    const ri = this.IRAM[(this.PSW._value & 0x18) + (o.value & 1)];
    o.get_XRi = () => me.get_XRAM_cell((me.P2._value << 8) | ri);
    return o;
  };
}
const c = new ctx.C(); c.sfr_extend(ctx.ports());
c.IDATA = Array.from(fs.readFileSync(romf)); c.reset();
for (const p of ['P0','P1','P2','P3']) c[p].set(0xFF);
const tr = fs.readFileSync(trf), R = 17, n = (tr.length - 65536) / R;
const names = ['PC','ACC','B','PSW','SP','DPTR','P0','P1','P2','P3','RAM'];
const seen = new Map();
let prev = '(reset)';
for (let i = 0; i < n; i++) {
  const pc0 = c.PC._value, op = c.IDATA[pc0], bytes = [0,1,2].map(k => c.IDATA[(pc0+k)&0xFFFF].toString(16).padStart(2,'0')).join(' ');
  c.execute_one();
  let h = 2166136261; for (let k = 0; k < 256; k++) h = Math.imul(h ^ c.IRAM[k], 16777619);
  const o = i * R, hw = [tr.readUInt16LE(o), tr[o+2], tr[o+3], tr[o+4], tr[o+5], tr.readUInt16LE(o+6), tr[o+8], tr[o+9], tr[o+10], tr[o+11], tr.readUInt32LE(o+12)];
  const sw = [c.PC._value, c.A._value, c.B._value, c.PSW._value, c.SP._value, c.DPTR._value, c.P0._value, c.P1._value, c.P2._value, c.P3._value, h >>> 0];
  const bad = names.map((nm, k) => hw[k] !== sw[k] ? `${nm}: core=${hw[k].toString(16)} js51=${sw[k].toString(16)}` : 0).filter(Boolean);
  if (bad.length) { console.log(`AVVIKELSE vid instruktion ${i}, PC=${pc0.toString(16)} [${bytes}]  ${bad.join('  ')}`); process.exit(1); }
  if (!seen.has(op)) seen.set(op, new Set()); seen.get(op).add(tr[o + 16]);
}
const x = tr.subarray(n * R); for (let k = 0; k < 65536; k++) if (x[k] !== c.XRAM[k]) { console.log('AVVIKELSE XRAM', k.toString(16), x[k], c.XRAM[k]); process.exit(1); }
if (process.env.CYC) { const o = {}; for (const [k, v] of seen) o[k] = [...v]; fs.writeFileSync(process.env.CYC, JSON.stringify(o)); }
console.log(`OK ${n} instruktioner, ${seen.size}/256 opcoder`);
