import json, os, random, re, subprocess, sys
JS51 = sys.argv[1]; SEEDS = int(os.environ.get('SEEDS', 300)); N = 3000
os.makedirs('build/t', exist_ok=True)
run = lambda *a, **k: subprocess.run(a, capture_output=True, text=True, **k)
fail = 0
def check(name, ok, info=''):
    global fail; fail += not ok
    print(('OK   ' if ok else 'FEL  ') + name + ('  ' + info if info else ''))

# Samma slumpade program i coren och js51
HOT = [0x80,0x81,0x82,0x83,0x90,0xA0,0xB0,0xD0,0xE0,0xF0] + [b+i for b in (0xD0,0xE0,0xF0,0x80,0x90) for i in range(8)]
cycles = {}
def random_test(name, tb, seeds):
    total, bad, seen = 0, '', set()
    for s in seeds:
        r = random.Random(s)
        rom = bytes(r.choice(HOT) if r.random() < .2 else r.randrange(256) for _ in range(65536))
        open('build/t/r.bin', 'wb').write(rom)
        h = run(tb, 'build/t/r.bin', str(N), *(['--mode6'] if s % 2 else []), '--trace', 'build/t/t.bin')
        if h.returncode: bad = f'frö {s}: ' + h.stdout; break
        p = run('node', 'sim/compare.js', JS51, 'build/t/r.bin', 'build/t/t.bin', env={**os.environ, 'CYC': 'build/t/c.json'})
        if p.returncode: bad = f'frö {s}: ' + p.stdout.strip() + p.stderr[-300:]; break
        total += N
        for k, v in json.load(open('build/t/c.json')).items(): cycles.setdefault(int(k), set()).update(v); seen.add(k)
    check(name, not bad, bad or f'{total} instruktioner, {len(seen)} av 256 opcoder')
random_test('slumpade program mot js51', 'build/cpu/tb', range(SEEDS))
random_test('samma sak genom externa bussen', 'build/chipcpu/tb', range(1000, 1000 + SEEDS))

# Maskincykler per opcode mot uCsim
p = run('python3', 'sim/ucsim_cycles.py'); ref = {int(k): v for k, v in json.loads(p.stdout).items()} if p.returncode == 0 else {}
diff = {f'{k:02X}': (sorted(v), ref.get(k)) for k, v in cycles.items() if v != {ref.get(k)}}
check('maskincykler per opcode mot uCsim', not diff and len(ref) == 256, str(diff) if diff else f'{len(cycles)} opcoder' + p.stderr[-200:])

def xram(tb, rom, n, *extra): return run(tb, rom, str(n), '--dump', *extra).stdout.split('\n', 1)[1].split()
def tobin(ihx, out):
    m = bytearray(65536)
    for l in open(ihx):
        b = bytes.fromhex(l.strip()[1:])
        if b[3] == 0: a = b[1]*256 + b[2]; m[a:a+b[0]] = b[4:4+b[0]]
    open(out, 'wb').write(m)

def asm(name, want, n, tbs, *extra):
    run('sdas8051', '-los', f'build/t/{name}.rel', f'tests/{name}.asm'); run('sdld', '-i', f'build/t/{name}.ihx', f'build/t/{name}.rel')
    tobin(f'build/t/{name}.ihx', f'build/t/{name}.bin'); want = want.split()
    for tb in tbs:
        for m in ([], ['--mode6']):
            g = xram(f'build/{tb}/tb', f'build/t/{name}.bin', n, *extra, *m)[:len(want)]
            d = [f'test {i}: fick {a}, vantade {b}' for i, (a, b) in enumerate(zip(g, want)) if a != b]
            check(f'{name}, {tb}, ' + ('6' if m else '12') + ' klockor', g == want, '; '.join(d))
asm('irq_timer', '06 20 02 F2 00 20 80 10 05 00 01 00 01 01 01 00 00 07 01 FB FF 01 00 08 5A', 1500, ['full', 'chip'], '--pins', '1')
asm('irq_hold', '00 00 01 5A', 6000, ['full', 'chip'], '--pins', '1')
asm('board', 'FF C3 C3 C4 07 17 37 67 00 33 5A', 400, ['chip'], '--rego')

asm('i2c', '08 18 28 28 28 08 18 28 10 40 50 58 A1 B2 08 20 5A', 25000, ['chip'], '--i2c', '50')
want_adc = '00 96 0D 55 A9 55 4D D5 FF C2 01 00 22 2A 72 55 5A'
asm('adc', want_adc, 1200, ['chip'])
h = run('build/chip/tb', 'build/t/adc.bin', '1200')
check('adc: 50 maskincykler, varav 8 sampling', 'ADC omvandling 600' in h.stdout and 'ADC sampling 96' in h.stdout and h.returncode == 0, h.stdout.strip())
g = xram('build/chip/tb', 'build/t/adc.bin', 1200, '--adcdead')[:17]
check('adc: krets som inte svarar hanger inte programmet', g[4] == g[8] == '00' and g[16] == '5A', ' '.join(g))
asm('uart', '55 A3 01 11 6C 01 F2 9E 3C 01 01 5A', 12000, ['chip'], '--loop')
h = run('build/chip/tb', 'build/t/uart.bin', '1000', '--loop')          # bara lage 1 hinner koras
check('uart: bitlangd fosc/(12*32*3)', 'kortaste TXD-puls 1152' in h.stdout, h.stdout.strip()[-60:])
asm('pcon', '00 00 FE 08 01 08 66 77 FF 00 5A', 14000, ['chip'], '--ew')
h = run('build/chip/tb', 'build/t/pcon.bin', '14000', '--ew')
check('T3 nollstaller i 3 maskincykler, PWM0 64/255', all(x in h.stdout.replace('\n', ' ') for x in ('T3 reset 36 ', 'PWM0 lag 128 ', 'PWM0 period 510 ')) and h.returncode == 0, h.stdout.strip())
h = run('build/sio1/tb')
check('sio1: tva noder, arbitrering, slav, bussfel, hastighet', h.returncode == 0, h.stdout.strip().replace('\n', ' | '))

# Busstider i T (en fas) mot databladets nominella varden (12-klockorslage)
spec = {'ALE hog': {2}, 'ALE->PSEN': {1}, 'PSEN lag': {3}, 'ALE->RD/WR': {3}, 'RD/WR lag': {6}, 'RD/WR->ALE': {1}}
for m in ([], ['--mode6']):
    h = run('build/chip/tb', 'build/t/board.bin', '400', '--rego', *m)
    got = {}
    for part in h.stdout.strip().split(' | ')[1:]:
        k, *v = re.split(r' (?=[\d.]+(?: |$))', part); got[k] = {float(x) for x in v}
    check('busstider, ' + ('6' if m else '12') + ' klockor', h.returncode == 0 and got == spec, h.stdout.strip())

run('sdcc', '-mmcs51', '-o', 'build/t/smoke.ihx', 'tests/smoke.c'); tobin('build/t/smoke.ihx', 'build/t/smoke.bin')
for tb in ('full', 'chip'):
  g = xram(f'build/{tb}/tb', 'build/t/smoke.bin', 600000)[:9]
  check(f'C-program fran SDCC, {tb}', g == '29 B1 01 01 3C 6C 15 FB 5A'.split(), ' '.join(g))
sys.exit(fail != 0)
