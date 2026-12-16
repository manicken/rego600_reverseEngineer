// heat_curve_patch_test.js - runs the original and the patched heat_curve_interpolate (0xF01E)
// in the simulator's 8051 VM (headless) and compares results and cycle counts.
//
//   node patch_tests/heat_curve_patch_test.js 80c552-sim heat_curve_speedup_patch.asm [full]
//
// "quick" (default, ~7 min): every x for two settings sets, every 11th x plus all
// breakpoints +-2 for the rest. "full": every x from -50.0 to +35.0 C for all sets.
const fs=require("fs"),path=require("path"),vm=require("vm")
const R=process.argv[2], PATCH=process.argv[3]
function makeCtx(){
  const ctx={console,performance:{now:()=>0},requestAnimationFrame:()=>{},window:{},Math,Uint32Array,Uint8Array,Array,Object,Map,Set,Error}
  ctx.globalThis=ctx; ctx.Setting=function(k,v){this.value=v}; ctx.curr_firmware={indirect_jumps:new Set(),code_map:[]}; vm.createContext(ctx)
  for(const f of ["51vm_core.js","51vm_operand.js","51vm_operation.js","51vm_opcode_decoder.js","51vm_ctl.js"])
    vm.runInContext(fs.readFileSync(path.join(R,"aimini_js51vm",f),"utf8"),ctx,{filename:f})
  vm.runInContext(fs.readFileSync(path.join(R,"builtin_code.js"),"utf8")+";this.ROM=builtin_flashCodeData;",ctx)
  vm.runInContext(fs.readFileSync(path.join(R,"components/assembler/asm51-browser.js"),"utf8"),ctx)
  return ctx
}
const ctx=makeCtx()
const _log=console.log; console.log=()=>{}; const asm=ctx.window.ASM51.assemble(fs.readFileSync(PATCH,"utf8")); console.log=_log
let maxAddr=0; for(const [a] of asm.bytes) maxAddr=Math.max(maxAddr,a)
console.log(`patch: ${asm.bytes.size} bytes, 0xF01E..0x${maxAddr.toString(16).toUpperCase()} (original routine ends 0xF5F3)`)
if(maxAddr>0xF5F3) throw new Error("patch too large")

function makeCpu(patched){
  const cpu=vm.runInContext("new _51cpu()",ctx)
  cpu.CODE=ctx.ROM.slice()
  if(patched) for(const [a,b] of asm.bytes) cpu.CODE[a]=b
  cpu.reset()
  return cpu
}
const SENT=0xFFF0
function call(cpu,addr,regs){
  cpu.SP.set(0xC0)
  // LCALL pushes PCL then PCH
  cpu.IRAM[0xC1]=SENT&0xFF; cpu.IRAM[0xC2]=SENT>>8; cpu.SP.set(0xC2)
  cpu.PSW.set(0)
  for(const [r,v] of Object.entries(regs)) cpu.IRAM[+r.slice(1)]=v&0xFF
  cpu.PC.set(addr)
  let cycles=0,n=0
  while(cpu.PC.get()!==SENT){
    const c=cpu.execute_one(); if(!c) throw new Error("exec error at "+cpu.PC.get().toString(16)+" "+JSON.stringify(cpu.error_info))
    cycles+=c; if(++n>5e6) throw new Error("runaway")
  }
  return {r:((cpu.IRAM[5]<<8)|cpu.IRAM[4]), cycles}
}
function setSettings(cpu,bytes){ for(let i=0;i<bytes.length;i++) cpu.XRAM[0x12EC+i]=bytes[i] }
function rnd(n){return Math.floor(Math.random()*n)}
// settings sets: realistic-ish (curve 0..100, fine adj -10..10, point adjustments -10..10) plus random bytes
function word(v){v&=0xFFFF;return [v>>8,v&0xFF]}
function settingsSet(kind){
  const b=new Array(62).fill(0)
  if(kind==="random"){ for(let i=0;i<62;i++) b[i]=rnd(256); return b }
  const put=(addr,v)=>{const [h,l]=word(v); b[addr-0x12EC]=h; b[addr-0x12EC+1]=l}
  put(0x12EC,rnd(101)); put(0x12EE,rnd(21)-10); put(0x12F2,rnd(101)); put(0x12F4,rnd(21)-10)
  for(let a=0x12FC;a<=0x1328;a+=4) put(a, kind==="flat"?0:rnd(21)-10)
  return b
}
let fails=0, tests=0, cyc={orig:[],patchCold:[],patchWarm:[]}
const sets=[]
for(let k=0;k<6;k++) sets.push(settingsSet("flat"))
for(let k=0;k<14;k++) sets.push(settingsSet("real"))
for(let k=0;k<4;k++) sets.push(settingsSet("random"))
const orig=makeCpu(false), pat=makeCpu(true)
const MODE=process.argv[4]||"quick"
// x values: around every breakpoint (+-2), the extremes, and a sweep
const edgeXs=[-32768,-1000,-501,-352,-351,-350,-349,32767,201,202,250,1000]
for(let b=-350;b<=200;b+=50) for(let d=-2;d<=2;d++) edgeXs.push(b+d)
function xsFor(s){
  const xs=new Set(edgeXs)
  const full = MODE==="full" || s===sets[0] || s===sets[6]
  const step = full ? 1 : 11
  for(let x=-500;x<=350;x+=step) xs.add(x)
  return [...xs]
}
let t0=Date.now()
for(const s of sets){ process.stderr.write(".")
  setSettings(orig,s); setSettings(pat,s)
  for(const curve of [0,1,2]){
    for(const x of xsFor(s)){
      // cold: invalidate patched cache by poking a slot (also tests settings change path below)
      const o=call(orig,0xF01E,{R7:(x>>8),R6:x,R4:curve})
      const p=call(pat,0xF01E,{R7:(x>>8),R6:x,R4:curve})
      tests++
      if(o.r!==p.r){ if(fails++<10) console.log(`MISMATCH curve ${curve} x ${x}: orig ${o.r.toString(16)} patched ${p.r.toString(16)}`) }
      if(x%17===0){ cyc.orig.push([x,o.cycles]); cyc.patchCold.push([x,p.cycles])
        const w=call(pat,0xF01E,{R7:(x>>8),R6:x,R4:curve}); cyc.patchWarm.push([x,w.cycles])
        if(w.r!==o.r){fails++; console.log("MISMATCH warm",curve,x)} }
    }
  }
}
// settings change between calls with the same x must not return a stale value
for(let k=0;k<100;k++){
  const s=settingsSet(k%3?"real":"random"); const x=rnd(800)-450, curve=rnd(2)
  call(pat,0xF01E,{R7:x>>8,R6:x,R4:curve})               // fill cache with old settings
  const i=rnd(62); s[i]=(s[i]+1+rnd(255))&0xFF             // change one byte
  setSettings(orig,s); setSettings(pat,s)
  const o=call(orig,0xF01E,{R7:x>>8,R6:x,R4:curve}), p=call(pat,0xF01E,{R7:x>>8,R6:x,R4:curve})
  tests++; if(o.r!==p.r){ if(fails++<20) console.log(`STALE after settings change: x ${x} curve ${curve} byte ${i}`) }
}
console.log(`(${((Date.now()-t0)/1000).toFixed(0)} s)`)
const stat=a=>{const v=a.map(e=>e[1]);return `min ${Math.min(...v)} max ${Math.max(...v)} avg ${Math.round(v.reduce((s,e)=>s+e,0)/v.length)}`}
console.log(`${tests} comparisons, ${fails} mismatches`)
console.log("cycles original      ", stat(cyc.orig))
console.log("cycles patched, miss ", stat(cyc.patchCold))
console.log("cycles patched, hit  ", stat(cyc.patchWarm))
for(const x of [-400,-350,-300,-200,0,100,195,200,250]){
  const e=cyc.orig.find(e=>e[0]>=x); const pc=cyc.patchCold.find(e=>e[0]>=x)
  if(e) console.log(`  x=${(e[0]/10).toFixed(1).padStart(6)} C  original ${String(e[1]).padStart(6)}  patched miss ${String(pc[1]).padStart(5)}`)
}
process.exit(fails?1:0)
