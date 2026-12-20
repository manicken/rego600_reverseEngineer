; UART med TXD kopplad till RXD (--loop). Timer 1 lage 2, TH1 = FD.
        .area CODE (ABS)
        .org 0x0000
        ljmp start
        .org 0x0023             ; avbrott
        jnb ti,1$
        clr ti
        inc r6
1$:     jnb ri,2$
        clr ri
        mov r5,sbuf
        inc r7
2$:     reti
        .org 0x0080
out:    movx @dptr,a
        inc dptr
        ret
rx:     jnb ri,.
        clr ri
        mov a,sbuf
        ljmp out
start:  mov sp,#0x40
        mov dptr,#0
        mov tmod,#0x20
        mov th1,#0xFD
        mov tl1,#0xFD
        setb tr1
        mov scon,#0x50          ; lage 1, REN
        mov sbuf,#0x55
        acall rx                ; 55
        mov sbuf,#0xA3
        jnb ti,.                ; forsta TI
        clr ti
        jnb ti,.                ; TI for den andra byten
        acall rx                ; A3
        mov c,rb8
        clr a
        rlc a
        acall out               ; 01: stoppbiten
        clr ti
        mov sbuf,#0x11          ; RI star kvar: nasta byte ska kastas
        jnb ri,.
        jnb ti,.
        clr ti
        mov sbuf,#0x22
        jnb ti,.
        mov r0,#200
1$:     djnz r0,1$
        mov r0,#200
2$:     djnz r0,2$
        acall rx                ; 11
        orl 0x87,#0x80          ; SMOD: dubbel hastighet
        mov scon,#0xF8          ; lage 3, SM2, REN, TB8 = 1
        mov sbuf,#0x6C
        acall rx                ; 6C
        mov c,rb8
        clr a
        rlc a
        acall out               ; 01
        jnb ti,.
        mov scon,#0xF0          ; TB8 = 0 med SM2 = 1: mottagaren ska strunta i byten
        mov sbuf,#0x77
        jnb ti,.
        mov r0,#200
3$:     djnz r0,3$
        mov a,scon
        acall out               ; F2: RI aldrig satt
        mov scon,#0x90          ; lage 2, 9 bitar, fosc/32
        mov sbuf,#0x9E
        acall rx                ; 9E
        jnb ti,.
        mov r5,#0               ; avbrott
        mov r6,#0
        mov r7,#0
        mov scon,#0x50
        mov ie,#0x90
        mov sbuf,#0x3C
        mov r0,#250
4$:     djnz r0,4$
        mov r0,#250
5$:     djnz r0,5$
        mov ie,#0
        mov a,r5
        acall out               ; 3C
        mov a,r6
        acall out               ; 01
        mov a,r7
        acall out               ; 01
        mov a,#0x5A
        acall out
        sjmp .
