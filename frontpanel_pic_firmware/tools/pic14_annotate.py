#!/usr/bin/env python3
"""
pic14_annotate.py - disassemble a PIC16 (14-bit core) Intel HEX file into a
labelled, bank-aware listing, with the names and comments from the analysis
of the REGO600 front panel firmware (PIC16C63A, display fw v0.50).

    python pic14_annotate.py <firmware.hex> > fp_v050_annotated.asm

Every line keeps the address and the raw opcode, so the listing can always
be checked against the hex. Bank tracking is simple: it follows BCF/BSF
STATUS,RP0 in address order and forgets the bank at every CALL target.
"""
import re
import sys

# ---------------------------------------------------------------- SFRs
SFR0 = {0x00: 'INDF', 0x01: 'TMR0', 0x02: 'PCL', 0x03: 'STATUS', 0x04: 'FSR', 0x05: 'PORTA', 0x06: 'PORTB',
        0x07: 'PORTC', 0x0A: 'PCLATH', 0x0B: 'INTCON', 0x0C: 'PIR1', 0x0D: 'PIR2', 0x0E: 'TMR1L', 0x0F: 'TMR1H',
        0x10: 'T1CON', 0x11: 'TMR2', 0x12: 'T2CON', 0x13: 'SSPBUF', 0x14: 'SSPCON', 0x15: 'CCPR1L',
        0x16: 'CCPR1H', 0x17: 'CCP1CON', 0x18: 'RCSTA', 0x19: 'TXREG', 0x1A: 'RCREG', 0x1B: 'CCPR2L',
        0x1C: 'CCPR2H', 0x1D: 'CCP2CON'}
SFR1 = {0x80: 'INDF', 0x81: 'OPTION_REG', 0x82: 'PCL', 0x83: 'STATUS', 0x84: 'FSR', 0x85: 'TRISA', 0x86: 'TRISB',
        0x87: 'TRISC', 0x8A: 'PCLATH', 0x8B: 'INTCON', 0x8C: 'PIE1', 0x8D: 'PIE2', 0x8E: 'PCON', 0x92: 'PR2',
        0x93: 'SSPADD', 0x94: 'SSPSTAT', 0x98: 'TXSTA', 0x99: 'SPBRG'}
COMMON = {0x00, 0x02, 0x03, 0x04, 0x0A, 0x0B}  # same in both banks

# ---------------------------------------------------------------- RAM names (bank 0)
RAM = {
    0x20: 'isr_w', 0x21: 'tmp', 0x22: 'isr_pclath', 0x23: 'isr_tmp', 0x24: 'isr_status', 0x25: 'isr_fsr',
    0x26: 'cmd_row', 0x27: 'cmd_col', 0x28: 'cmd_char', 0x29: 'byte4', 0x2A: 'byte5',
    0x2C: 'tx_a', 0x2D: 'tx_b', 0x2E: 'rx_ptr', 0x2F: 'rx_left',
    0x30: 'unused_30', 0x31: 'btn_new', 0x32: 'btn_last', 0x33: 'blink_div10', 0x34: 'blink_div2',
    0x35: 'blink_phase', 0x36: 'wheel_count', 0x37: 'led_shift', 0x38: 'charset_cur', 0x39: 'buf_ptr',
    0x3A: 'cell_addr', 0x3B: 'rx_buf0', 0x3C: 'rx_buf1', 0x3D: 'rx_buf2', 0x3E: 'rx_buf3', 0x3F: 'rx_buf4',
    0x40: 'rx_overflow', 0x41: 'lcd_data_arg', 0x42: 'lcd_cmd_arg', 0x43: 'goto_row', 0x44: 'goto_col',
    0x45: 'cs_new', 0x46: 'cs_old', 0x47: 'dly_lo', 0x48: 'dly_hi', 0x4B: 'dly_inner',
    0x4E: 'led_steady', 0x4F: 'led_blink', 0x50: 'bit_cnt', 0x51: 'btn_s1', 0x52: 'btn_s2', 0x53: 'tmp53',
}
BIT = {
    ('STATUS', 0): 'C', ('STATUS', 2): 'Z', ('STATUS', 5): 'RP0',
    ('INTCON', 1): 'INTF', ('INTCON', 2): 'T0IF', ('INTCON', 4): 'INTE', ('INTCON', 5): 'T0IE',
    ('INTCON', 6): 'PEIE', ('INTCON', 7): 'GIE',
    ('PIR1', 3): 'SSPIF', ('PIE1', 3): 'SSPIE',
    ('SSPCON', 4): 'CKP', ('SSPCON', 6): 'SSPOV', ('SSPCON', 7): 'WCOL',
    ('SSPSTAT', 2): 'R_W', ('SSPSTAT', 5): 'D_A',
    ('PORTA', 4): 'LCD_RS', ('PORTA', 5): 'LCD_RW',
    ('PORTB', 1): 'ENC_B', ('PORTB', 5): 'SR_STROBE', ('PORTB', 6): 'SR_DATA', ('PORTB', 7): 'SR_CLOCK',
    ('PORTC', 0): 'LCD_E', ('PORTC', 6): 'BTN_POWER', ('PORTC', 7): 'ATTN',
}

# ---------------------------------------------------------------- code labels / comments
LABELS = {
    0x000: 'reset', 0x004: 'int_vector', 0x005: 'nop_ret', 0x007: 'lcd_short_delay', 0x00E: 'lcd_pulse_e',
    0x013: 'lcd_init', 0x046: 'lcd_data', 0x05B: 'lcd_cmd', 0x070: 'lcd_goto', 0x0A4: 'init',
    0x113: 'charset_task', 0x128: 'delay_ms', 0x143: 'lcd_refresh', 0x15A: 'leds_task', 0x17B: 'buttons_task',
    0x1AD: 'cgram_load_normal', 0x210: 'cgram_load_bars', 0x293: 'isr', 0x2C3: 'isr_ssp_data',
    0x327: 'isr_tmr0', 0x33D: 'isr_wheel', 0x379: 'isr_exit', 0x385: 'main', 0x386: 'main_loop',
}
BLOCK = {  # comment block printed before the address
    0x000: 'reset vector: jump to main (page 1 via PCLATH)',
    0x007: 'about 34 us: 6 x CALL to a RETURN - used instead of the LCD busy flag',
    0x00E: 'LCD E pulse on RC0',
    0x013: 'HD44780 init, 4-bit: 125 ms, 0x3 x3 (5 ms apart), 0x2, then 0x28 0x08 0x01 0x0C 0x06 (2 ms each)',
    0x046: 'write W as data (RS=RA4=1, R/W=RA5=0): high nibble then low nibble on RA0..RA3',
    0x05B: 'write W as command (RS=0)',
    0x070: 'set DDRAM address: FSR = row 1..4, W = column 1..20 -> 0x80/0xC0/0x94/0xD4 + col-1',
    0x0A4: 'init: ports, OPTION (TMR0 1:256, RB pull-ups on, INT on falling edge), LCD, buffers, SSP slave 0x08',
    0x0B3: 'clear the 80-byte text buffer 0xA1..0xF0 with spaces',
    0x0C5: 'start screen: "CONLEGO" row 2 col 7, "CL83-0035" row 3 col 6',
    0x0E5: 'SSP: I2C slave, 7-bit address SSPADD=0x10 (0x08), SSPCON=0x36, SSP interrupt on',
    0x0F6: 'initial button state; byte A = 0, byte B = held buttons (active high)',
    0x103: 'blink dividers 10 and 2, byte4 = 0 (all LEDs and backlight off), normal CGRAM',
    0x10E: 'interrupts: T0IE, INTE (wheel), PEIE (SSP), GIE',
    0x113: 'byte4 bit 7 changed? -> reload CGRAM with the bar or the normal set',
    0x128: 'delay of (FSR:W) x ~0.97 ms (95 x 10 cycles), CLRWDT in the inner loop',
    0x143: 'rewrite the whole display from the buffer: DDRAM 0x00, then 80 bytes 0xA1..0xF0 in a row\n'
           '(buffer order row1,row3,row2,row4 = HD44780 20x4 DDRAM order; AC jumps 0x27 -> 0x40 itself)',
    0x15A: 'LEDs: out = (byte4 & ~byte5) | (byte4 & byte5 & blink_phase)\n'
           'shift bits 0..6 LSB first into the 4094 (data RB6, clock RB7), then strobe RB5',
    0x17B: 'buttons: sample RB2..RB4 + RC6, wait 20 ms, sample again; if stable and changed:\n'
           '  B bits 2..5 = held (active high), A bits 2..5 |= changed bits (press OR release), ATTN (RC7) = 1',
    0x1AD: 'CGRAM chars 0..5 (codes 8/0, 1..5): a-ring, A-ring, A-umlaut, arrow down, arrow up, special;\n'
           'chars 6 and 7 are NOT written: they keep the bar shapes after a bars -> normal switch',
    0x210: 'CGRAM chars 0..7: bar graph shapes',
    0x293: 'interrupt: save W/STATUS/FSR/PCLATH',
    0x29E: 'SSP interrupt?',
    0x2A4: 'address byte (D/A = 0): read SSPBUF',
    0x2AA: 'master READ: ATTN = 0, send byte A, wait for the 2nd byte (busy wait in the ISR), send byte B,\n'
           'then A = 0, wheel count = 0, B &= 0x7C (wheel bits 0,1,7 cleared, buttons stay)',
    0x2BE: 'master WRITE address: rx_ptr = 0x3B, 5 bytes to go',
    0x2C3: 'data byte from the master: stored at rx_ptr (extra bytes overwrite 0x40)',
    0x2DA: '5th byte: copy to cmd_row/col/char, byte4, byte5 (byte4/5 apply even if row/col are invalid)',
    0x2E5: 'col must be 1..20, row 1..4 (row 1 -> 0xA0+col, row 2 -> 0xC8+col, row 3 -> 0xB4+col, row 4 -> 0xDC+col)',
    0x327: 'TMR0: reload 0x3D (195 x 256 us = 49.9 ms); /2 /10 -> blink_phase ^= 0xFF every ~1 s',
    0x33D: 'RB0/INT (wheel, falling edge): RB1 high -> count++, low -> count--\n'
           'B bits 0..1 = |count| (max 3), B bit 7 = direction (1 = count < 0), A bit 0 = 1, ATTN = 1',
    0x385: 'main: init, then forever: CLRWDT, display refresh, LEDs, buttons (20 ms debounce), charset',
}
INLINE = {
    0x0A9: 'TRISB = 0x1F: RB0..RB4 in, RB5..RB7 out', 0x0AB: 'OPTION = 0x07', 0x0AF: 'TRISC = 0x5A',
    0x0E9: 'SSPADD = 0x10', 0x0EF: 'SSPCON = 0x36: SSPEN, CKP, I2C slave 7-bit',
    0x101: 'B = ~raw & 0x3C', 0x2BB: 'B &= 0x7C', 0x32A: 'TMR0 = 0x3D',
    0x1A1: 'B = held (active high)', 0x1A7: 'A |= changed',
}


def load_hex(path):
    mem, base = {}, 0
    for line in open(path):
        line = line.strip()
        if not line.startswith(':'):
            continue
        b = bytes.fromhex(line[1:])
        n, addr, typ = b[0], (b[1] << 8) | b[2], b[3]
        if typ == 4:
            base = ((b[4] << 8) | b[5]) << 16
        elif typ == 0:
            for i in range(n):
                mem[base + addr + i] = b[4 + i]
    return {a // 2: mem[a] | (mem[a + 1] << 8) for a in mem if a % 2 == 0 and a + 1 in mem}


def reg_name(f, bank):
    if f in COMMON:
        return SFR0[f]
    if bank == 1:
        a = f | 0x80
        if a in SFR1:
            return SFR1[a]
        return 'buf_%02X' % a if 0xA0 <= a <= 0xF0 else 'r%02X' % a
    if bank == 0:
        if f in SFR0:
            return SFR0[f]
        return RAM.get(f, 'r%02X' % f)
    return '?%02X' % f  # bank unknown


def disasm(op, bank, labels):
    f, d, b, k = op & 0x7F, (op >> 7) & 1, (op >> 7) & 7, op & 0xFF
    dest = ',F' if d else ',W'
    top = op >> 12
    if top == 0:
        fixed = {0x0008: 'RETURN', 0x0009: 'RETFIE', 0x0063: 'SLEEP', 0x0064: 'CLRWDT'}
        if op in fixed:
            return fixed[op]
        if op & 0xFF9F == 0:
            return 'NOP'
        sub = (op >> 8) & 0xF
        r = reg_name(f, bank)
        if sub == 0:
            return 'MOVWF   %s' % r
        if sub == 1:
            return ('CLRF    %s' % r) if d else 'CLRW'
        names = ['', '', 'SUBWF', 'DECF', 'IORWF', 'ANDWF', 'XORWF', 'ADDWF', 'MOVF', 'COMF', 'INCF', 'DECFSZ',
                 'RRF', 'RLF', 'SWAPF', 'INCFSZ']
        return '%-7s %s%s' % (names[sub], r, dest)
    if top == 1:
        r = reg_name(f, bank)
        return '%-7s %s,%s' % (['BCF', 'BSF', 'BTFSC', 'BTFSS'][(op >> 10) & 3], r, BIT.get((r, b), str(b)))
    if top == 2:
        t = op & 0x7FF
        return '%-7s %s' % ('GOTO' if op & 0x800 else 'CALL', labels.get(t, '0x%03X' % t))
    s = (op >> 8) & 0x3F
    if s >> 2 == 0xC:
        return 'MOVLW   0x%02X' % k
    if s >> 2 == 0xD:
        return 'RETLW   0x%02X' % k
    lit = {0x38: 'IORLW', 0x39: 'ANDLW', 0x3A: 'XORLW'}
    if s in lit:
        return '%-7s 0x%02X' % (lit[s], k)
    if s >> 1 == 0x1E:
        return 'SUBLW   0x%02X' % k
    if s >> 1 == 0x1F:
        return 'ADDLW   0x%02X' % k
    return 'DW      0x%04X' % op


def main():
    words = load_hex(sys.argv[1])
    code = {a: v for a, v in words.items() if a < 0x2000 and v != 0x3FFF}
    labels = dict(LABELS)
    call_targets = {0x000, 0x004}
    for v in code.values():
        if v >> 12 == 2:
            t = v & 0x7FF
            if not v & 0x800:
                call_targets.add(t)
            # page 1 targets (PCLATH bit 3) do not occur in this firmware: all code is below 0x800
            labels.setdefault(t, 'L%03X' % t)
    print('; REGO600 front panel, PIC16C63A @ 4 MHz (XT), display firmware v0.50 - annotated disassembly')
    print('; generated by tools/pic14_annotate.py - see README.md for the analysis')
    cfg = words.get(0x2007)
    if cfg is not None:
        print('; CONFIG 0x2007 = 0x%04X: XT osc, WDT on, PWRT off, BOR on, no code protection' % cfg)
    print()
    bank = None
    for a in sorted(code):
        v = code[a]
        # a subroutine sets its own bank; a jump target inside a routine keeps
        # the running bank (the compiler sets RP0 before every access anyway)
        if a in call_targets:
            bank = None
        if a in BLOCK:
            print()
            for line in BLOCK[a].split('\n'):
                print('; ' + line)
        if a in labels:
            print('%s:' % labels[a])
        text = disasm(v, bank, labels)
        comment = INLINE.get(a, '')
        print('    %04X  %04X  %-32s%s' % (a, v, text, ('; ' + comment) if comment else ''))
        if v == 0x1283:
            bank = 0
        elif v == 0x1683:
            bank = 1


if __name__ == '__main__':
    main()
