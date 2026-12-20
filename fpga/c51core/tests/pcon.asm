; PCON, idle, vakthunden T3 och PWM. XRAM 0x20 minns over nollstallningen.
        .area CODE (ABS)
        PCON_ = 0x87
        T3   = 0xFF
        PWM0 = 0xFC
        PWMP = 0xFE
        .org 0x0000
        ljmp start
        .org 0x000B
        inc r7
        clr tr0
        reti
        .org 0x0080
out:    movx @dptr,a
        inc dptr
        ret
start:  mov sp,#0x40
        mov dptr,#0x20
        movx a,@dptr
        cjne a,#0xA5,first
        ljmp second
first:  mov a,#0xA5
        movx @dptr,a
        mov dptr,#0
        mov a,PCON_
        acall out               ; 00
        mov T3,#0x80            ; utan WLE: ska inte ga
        mov a,T3
        acall out               ; 00
        orl PCON_,#0x18         ; WLE och GF1
        mov T3,#0xFE
        mov a,T3
        acall out               ; FE
        mov a,PCON_
        acall out               ; 08: WLE slacktes av laddningen
; idle: Timer 0 ska vacka, och instruktionen efter IDL kors forst nar avbrottet ar klart
        mov r7,#0
        mov tmod,#1
        mov th0,#0xFF
        mov tl0,#0x00
        mov ie,#0x82
        setb tr0
        orl PCON_,#1
        mov a,r7
        acall out               ; 01
        mov a,PCON_
        acall out               ; 08: IDL slacktes
        mov ie,#0
; mata vakthunden sex ganger med en maskincykeltid som annars racker till en nollstallning
        mov r2,#6
1$:     orl PCON_,#0x10
        mov T3,#0xFE            ; 4096 maskincykler
        mov r1,#6
2$:     mov r0,#250
        djnz r0,.
        djnz r1,2$              ; ca 3000
        djnz r2,1$
        mov a,#0x66
        acall out               ; 66: overlevde
        mov 0x30,#0x77          ; internt RAM ska overleva
        mov p1,#0x0F
        mov PWMP,#0
        mov PWM0,#0x40
        sjmp .                  ; sluta mata
second: mov dptr,#7
        mov a,0x30
        acall out               ; 77
        mov a,p1
        acall out               ; FF: porten nollstalld
        mov a,PWM0
        acall out               ; 00
        mov a,#0x5A
        acall out
1$:     orl PCON_,#0x10
        mov T3,#0
        sjmp 1$
