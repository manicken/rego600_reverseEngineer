; Sveper Timer 0 (hog prioritet) en maskincykel i taget over en RETI och en CLR EA.
;  - efter RETI ska minst en instruktion i huvudprogrammet hinna koras
;  - efter CLR EA far inget avbrott tas
; Resultat i XRAM: fel efter CLR EA, fel efter RETI, antal T0-avbrott > 0, 5A
        .area CODE (ABS)
        .org 0x0000
        ljmp start
        .org 0x000B
        ljmp i_t0
        .org 0x0013
        mov 0x32,r1             ; var huvudprogrammet stod
        setb 0x00
        nop
        nop
        reti
        .org 0x0080
i_t0:   push psw
        push acc
        mov r7,#1
        jb ea,1$
        inc 0x31                ; fel: avbrott fast EA = 0
1$:     mov a,sp
        cjne a,#0x44,2$         ; avbrot vi huvudprogrammet (inte INT1-rutinen)?
        jnb 0x00,2$             ; INT1-rutinen klar?
        mov a,r1
        cjne a,0x32,2$
        inc 0x33                ; fel: ingen instruktion kordes efter RETI
2$:     pop acc
        pop psw
        reti
start:  mov sp,#0x40
        mov 0x31,#0
        mov 0x33,#0
        mov r7,#0
        mov tmod,#1
        mov ip,#2               ; T0 hog, INT1 lag
        mov r2,#0xC0
loop:   mov tcon,#0x04          ; INT1 flanktriggad, timer stoppad
        clr 0x00
        mov r1,#0
        mov tl0,r2
        mov th0,#0xFF
        mov ie,#0x86
        setb tr0
        setb ie1                ; begar INT1 fran program
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        clr ea
        nop
        nop
        inc r2
        cjne r2,#0,loop
        mov dptr,#0
        mov a,0x31
        movx @dptr,a
        inc dptr
        mov a,0x33
        movx @dptr,a
        inc dptr
        mov a,r7
        movx @dptr,a
        inc dptr
        mov a,#0x5A
        movx @dptr,a
        sjmp .
