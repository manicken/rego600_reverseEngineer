; ADCON/ADCH genom ADC10662. Modellen ger 2A5, 3FF, 000, 155 i tur och ordning.
        .area CODE (ABS)
        P5    = 0xC4
        ADCON = 0xC5
        ADCH  = 0xC6
        .org 0x0000
        ljmp start
        .org 0x0053
        inc r7
        mov r6,ADCH
        anl ADCON,#0xEF         ; hardvaran slacker inte ADCI
        reti
        .org 0x0080
out:    movx @dptr,a
        inc dptr
        ret
wait:   mov a,ADCON
        jnb acc.4,wait
        ret
start:  mov sp,#0x40
        mov dptr,#0
        mov a,ADCON
        lcall out               ; 00
        mov a,P5
        lcall out               ; 96
        mov ADCON,#0x0D         ; starta kanal 5
        mov ADCON,#0x02         ; ADCS gar inte att nolla, kanalen ar last
        mov a,ADCON
        lcall out               ; 0D
        lcall wait
        lcall out               ; 55: bit 1-0 = 01, ADCI, kanal 5
        mov a,ADCH
        lcall out               ; A9
        mov ADCON,#0x1E         ; ADCI kvar: ny start blockeras
        mov a,ADCON
        lcall out               ; 55
        mov ADCON,#0x0E         ; nolla ADCI och starta samtidigt: samma kanal
        mov a,ADCON
        lcall out               ; 4D
        lcall wait
        lcall out               ; D5
        mov a,ADCH
        lcall out               ; FF
        mov ADCON,#0
        mov ADCON,#0x02         ; nu gar kanalen att andra
        mov a,ADCON
        lcall out               ; C2
        mov r7,#0
        mov r6,#0xEE
        mov 0xA8,#0xC0          ; avbrott: EA + EAD
        mov ADCON,#0x0A
        mov r0,#60
1$:     djnz r0,1$
        mov 0xA8,#0
        mov a,r7
        lcall out               ; 01
        mov a,r6
        lcall out               ; 00
        clr p1.5                ; STADC = P1.5 i testbanken
        mov ADCON,#0x22         ; ADEX
        nop
        nop
        mov a,ADCON
        lcall out               ; 22
        setb p1.5
        nop
        nop
        nop
        mov a,ADCON
        lcall out               ; 2A: startad av flanken
        lcall wait
        lcall out               ; 72
        mov a,ADCH
        lcall out               ; 55
        mov a,#0x5A
        lcall out
        sjmp .
