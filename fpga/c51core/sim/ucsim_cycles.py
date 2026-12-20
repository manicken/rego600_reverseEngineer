# Fragar uCsim (s51) hur manga maskincykler varje opcode tar. Skriver JSON.
import json, re, subprocess
cmd = []
for op in range(256):
    cmd += ['reset', f'set memory rom 0 0x{op:02x} 0x30 0x02', 'state', 'step', 'state']
out = subprocess.run(['s51', '-t', '51'], input='\n'.join(cmd + ['quit']) + '\n', capture_output=True, text=True).stdout
t = [int(x) for x in re.findall(r'Total time since last reset=.*\((\d+) clks\)', out)]
assert len(t) == 512, len(t)
print(json.dumps({i: (t[2*i+1] - t[2*i]) // 12 for i in range(256)}))
