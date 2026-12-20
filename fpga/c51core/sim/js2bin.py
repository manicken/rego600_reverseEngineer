# builtin_code.js / builtin_data.js fran 80c552-sim -> binarfil.  python3 js2bin.py IN.js UT.bin
import re, sys
b = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})\b', open(sys.argv[1]).read()))
open(sys.argv[2], 'wb').write(b); print(len(b), 'byte')
