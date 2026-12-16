; heat_curve_speedup_patch.asm - faster heat_curve_interpolate (0xF01E), same results
;
; The original heat_curve_interpolate(x = GT2 in 0.1 C, R4 = curve) walks the
; 11 segments between the breakpoints -35, -30 ... +20 C one after another and
; calls heat_curve_point (0xEBE7, ~2000 cycles of 32-bit maths) once per
; segment it passes: up to 12 calls, ~26000 cycles at +10 C. calc_heat_curves
; calls it twice per main loop pass (curve 0 and curve 1).
;
; This patch replaces the whole routine (0xF01E..0xF5F3) with:
;   level 3: a result cache per curve. If GT2 and the settings that
;            heat_curve_point reads (XRAM 0x12EC..0x1329) are unchanged
;            since the last call, the stored result is returned at once.
;   level 1: otherwise the segment is found with a short compare loop and
;            heat_curve_point is called only for its two ends (x < -35 C:
;            point 0 only, x > +20 C: point 11 only). The interpolation
;            itself is the original instruction sequence, with the segment's
;            upper breakpoint taken from XRAM instead of an immediate.
;
; Results are bit-identical to the original: patch_tests/heat_curve_patch_test.js
; runs both in the simulator's VM (14410 comparisons, 0 mismatches: every x
; from -50.0 to +35.0 C for two settings sets, every breakpoint +-2, curves
; 0/1/2, realistic and random settings, settings changed between calls).
; Cycles per call: original 3300..63000 (avg 20700), patched 2700..13000 when
; something changed, ~1120 when nothing did. Differences that are
; not results: the scratch IRAM 0x29..0x3B (overlay locals of these
; routines) and R0..R3/R6/R7/B/DPTR hold other values on return; callers
; only use R5:R4.
;
; XRAM used (believed free: no firmware reference above 0x3D00 except the
; 29F040 command addresses; the boot code zero-fills 0x0000..0x7FFF, so the
; cache starts out invalid):
;   0x7EEC..0x7F29  copy of 0x12EC..0x1329 (same low byte, DPH + 0x6C)
;   0x7F40..0x7F44  curve 0 slot: valid (0x5A), x hi, x lo, result hi, lo
;   0x7F45..0x7F49  curve 1 slot
;   0x7F4A..0x7F4B  upper breakpoint of the current segment (hi, lo)

HC_POINT    EQU 0xEBE7      ; heat_curve_point(R4 curve, R7:R6 index) -> R5:R4
MUL_R4R5    EQU 0x0136      ; fixed_mul_8_8_r2r3_r0r1_r4r5_wrapper
MUL_R6R7    EQU 0x012F      ; fixed_mul_8_8_r2r3_r0r1_r6r7_wrapper
SDIV16      EQU 0x0160      ; signed_divide_16bit_wrapper

HC_SLOT0    EQU 0x7F40
HC_SLOT1    EQU 0x7F45
HC_XB       EQU 0x7F4A
HC_VALID    EQU 0x5A

; IRAM locals, as in the original: 0x3D/0x3E = x (hi/lo), 0x3C = curve,
; 0x38/0x39 = lower point (hi/lo), 0x3A/0x3B = upper point (hi/lo)

ORG 0xF01E
heat_curve_interpolate:
    MOV  R0,#0x3D
    MOV  A,R7
    MOV  @R0,A
    INC  R0
    MOV  A,R6
    MOV  @R0,A
    MOV  R0,#0x3C
    MOV  A,R4
    MOV  @R0,A

    ; ---- level 3: cached result? ----
    LCALL hc_settings_check
    LCALL hc_slot_dptr
    MOVX A,@DPTR
    CJNE A,#HC_VALID,hc_compute
    INC  DPTR
    MOVX A,@DPTR
    MOV  R0,#0x3D
    XRL  A,@R0
    JNZ  hc_compute
    INC  DPTR
    MOVX A,@DPTR
    INC  R0
    XRL  A,@R0
    JNZ  hc_compute
    INC  DPTR
    MOVX A,@DPTR
    MOV  R5,A
    INC  DPTR
    MOVX A,@DPTR
    MOV  R4,A
    RET

hc_compute:
    LCALL hc_calc
    LCALL hc_slot_dptr
    MOV  A,#HC_VALID
    MOVX @DPTR,A
    INC  DPTR
    MOV  R0,#0x3D
    MOV  A,@R0
    MOVX @DPTR,A
    INC  DPTR
    INC  R0
    MOV  A,@R0
    MOVX @DPTR,A
    INC  DPTR
    MOV  A,R5
    MOVX @DPTR,A
    INC  DPTR
    MOV  A,R4
    MOVX @DPTR,A
    RET

; DPTR = cache slot of the curve in 0x3C (0 -> slot 0, anything else -> slot 1,
; like heat_curve_point, which tests the curve with JNZ)
hc_slot_dptr:
    MOV  R0,#0x3C
    MOV  A,@R0
    MOV  DPTR,#HC_SLOT0
    JZ   hc_slot_done
    MOV  DPTR,#HC_SLOT1
hc_slot_done:
    RET

; compare XRAM 0x12EC..0x1329 with its copy at 0x7EEC..0x7F29; update the copy
; and invalidate both slots if anything changed (~1100 cycles)
hc_settings_check:
    MOV  DPTR,#0x12EC
    MOV  R2,#62
    MOV  R3,#0
hc_sc_loop:
    MOVX A,@DPTR
    MOV  B,A
    MOV  A,DPH
    ADD  A,#0x6C
    MOV  DPH,A
    MOVX A,@DPTR
    CJNE A,B,hc_sc_diff
hc_sc_next:
    MOV  A,DPH
    ADD  A,#0x94             ; -0x6C
    MOV  DPH,A
    INC  DPTR
    DJNZ R2,hc_sc_loop
    MOV  A,R3
    JZ   hc_sc_done
    CLR  A
    MOV  DPTR,#HC_SLOT0
    MOVX @DPTR,A
    MOV  DPTR,#HC_SLOT1
    MOVX @DPTR,A
hc_sc_done:
    RET
hc_sc_diff:
    MOV  A,B
    MOVX @DPTR,A
    MOV  R3,#1
    SJMP hc_sc_next

; ---- level 1: the original algorithm, without the walk ----
; R5:R4 = curve value at x (0x3D/0x3E) for curve 0x3C
hc_calc:
    ; x < -35.0 C (0xFEA2)? -> point 0 (original: CLR C / SUBB #0xA2 / #0x7E)
    CLR  C
    MOV  R0,#0x3E
    MOV  A,@R0
    SUBB A,#0xA2
    DEC  R0
    MOV  A,@R0
    XRL  A,#0x80
    SUBB A,#0x7E
    JNC  hc_not_below
    MOV  R6,#0
    LCALL hc_point_to_lower
    MOV  R0,#0x38
    MOV  A,@R0
    MOV  R5,A
    INC  R0
    MOV  A,@R0
    MOV  R4,A
    RET

hc_not_below:
    ; x > +20.0 C (0x00C8)? -> point 11 (original: SETB C / SUBB #0xC8 / #0x80, JC)
    SETB C
    MOV  R0,#0x3E
    MOV  A,@R0
    SUBB A,#0xC8
    DEC  R0
    MOV  A,@R0
    XRL  A,#0x80
    SUBB A,#0x80
    JC   hc_in_range
    MOV  R6,#11
    LCALL hc_point_to_upper
    MOV  R0,#0x3A
    MOV  A,@R0
    MOV  R5,A
    INC  R0
    MOV  A,@R0
    MOV  R4,A
    RET

hc_in_range:
    ; first segment i whose upper breakpoint xb = -300 + 50*i is >= x
    ; (the original's test per segment: SETB C / x - xb, JNC = x > xb)
    MOV  R2,#0              ; i
    MOV  R4,#0xD4           ; xb lo (-300 = 0xFED4)
    MOV  R5,#0xFE           ; xb hi
hc_seg_loop:
    SETB C
    MOV  R0,#0x3E
    MOV  A,@R0
    SUBB A,R4
    MOV  R3,A               ; (low result not needed, keep C)
    MOV  A,R5
    XRL  A,#0x80
    MOV  R1,A
    DEC  R0
    MOV  A,@R0
    XRL  A,#0x80
    SUBB A,R1
    JC   hc_seg_found       ; x <= xb
    MOV  A,R4
    ADD  A,#50
    MOV  R4,A
    MOV  A,R5
    ADDC A,#0
    MOV  R5,A
    INC  R2
    SJMP hc_seg_loop

hc_seg_found:
    MOV  DPTR,#HC_XB
    MOV  A,R5
    MOVX @DPTR,A
    INC  DPTR
    MOV  A,R4
    MOVX @DPTR,A
    MOV  A,R2
    MOV  R6,A
    PUSH ACC
    LCALL hc_point_to_lower ; point i   -> 0x38/0x39
    POP  ACC
    INC  A
    MOV  R6,A
    LCALL hc_point_to_upper ; point i+1 -> 0x3A/0x3B

    ; ---- interpolation: the original sequence (e.g. 0xF07A..0xF0C2) ----
    CLR  C
    MOV  R0,#0x3B
    MOV  R1,#0x39
    MOV  A,@R1
    SUBB A,@R0
    MOV  R4,A
    DEC  R0
    DEC  R1
    MOV  A,@R1
    SUBB A,@R0
    MOV  R5,A
    CLR  A
    MOV  R3,A
    MOV  R2,#0x64
    LCALL MUL_R4R5
    CLR  A
    MOV  R3,A
    MOV  R2,#0x32
    LCALL SDIV16
    MOV  DPTR,#HC_XB+1      ; xb lo (original: MOV A,#imm)
    MOVX A,@DPTR
    CLR  C
    XCH  A,R0
    MOV  R6,A
    XCH  A,R0
    XCH  A,R1
    MOV  R7,A
    XCH  A,R1
    MOV  R0,#0x3E
    SUBB A,@R0
    MOV  R4,A
    DEC  R0
    MOV  DPTR,#HC_XB        ; xb hi (MOV DPTR / MOVX keep C)
    MOVX A,@DPTR
    SUBB A,@R0
    MOV  R5,A
    MOV  A,R4
    MOV  R2,A
    MOV  A,R5
    MOV  R3,A
    LCALL MUL_R6R7
    CLR  A
    MOV  R3,A
    MOV  R2,#0x64
    LCALL SDIV16
    MOV  A,R0
    MOV  R4,A
    MOV  A,R1
    MOV  R5,A
    MOV  R0,#0x3B
    MOV  A,R4
    ADD  A,@R0
    MOV  R4,A
    DEC  R0
    MOV  A,R5
    ADDC A,@R0
    MOV  R5,A
    RET

; heat_curve_point(curve 0x3C, index R6) -> 0x38/0x39
hc_point_to_lower:
    MOV  R0,#0x3C
    MOV  A,@R0
    MOV  R4,A
    MOV  R7,#0
    LCALL HC_POINT
    MOV  R0,#0x38
    MOV  A,R5
    MOV  @R0,A
    INC  R0
    MOV  A,R4
    MOV  @R0,A
    RET

; heat_curve_point(curve 0x3C, index R6) -> 0x3A/0x3B
hc_point_to_upper:
    MOV  R0,#0x3C
    MOV  A,@R0
    MOV  R4,A
    MOV  R7,#0
    LCALL HC_POINT
    MOV  R0,#0x3A
    MOV  A,R5
    MOV  @R0,A
    INC  R0
    MOV  A,R4
    MOV  @R0,A
    RET
hc_end:
