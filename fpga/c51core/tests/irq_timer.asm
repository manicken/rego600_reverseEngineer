; Riktade tester for timers och avbrott. Varje test skriver sitt resultat till XRAM,
; run_tests.py jamfor med de vantade vardena.
; P1.0->INT0  P1.1->INT1  P1.2->T0  P1.3->T1 (kopplat i tb med --pins 1)
        .area CODE (ABS)
        .org 0x0000
        ljmp start
        .org 0x0003
        ljmp i_x0
        .org 0x000B
        ljmp i_t0
        .org 0x0013
        ljmp i_x1
        .org 0x001B
        ljmp i_t1
        .org 0x0080
out:    movx @dptr,a            ; skriv resultat, nasta adress
        inc dptr
        ret

i_x0:   inc r7                  ; antal INT0
        mov a,r6                ; kom vi in medan INT1-rutinen korde?
        mov r5,a
        reti
i_t0:   inc r4
        reti
i_x1:   mov r6,#1               ; lag prioritet
        clr p1.0                ; utlos INT0 (hog prioritet) inne i rutinen
        nop
        nop
        nop
        nop
        setb p1.0
        mov r6,#0
        reti
i_t1:   inc r3
        reti

start:  mov dptr,#0
        mov sp,#0x40
; --- 0: timer 0 lage 1 raknar maskincykler: mellan SETB TR0 och CLR TR0
        mov tmod,#0x01
        mov tl0,#0
        mov th0,#0
        setb tr0
        nop
        nop
        nop
        nop
        nop
        clr tr0
        mov a,tl0
        lcall out               ; 6
; --- 1: overgang FFFF -> 0000 satter TF0
        mov tl0,#0xFE
        mov th0,#0xFF
        setb tr0
        nop
        nop
        nop
        clr tr0
        mov a,tcon
        lcall out               ; 20
        mov a,tl0
        lcall out               ; 2
        clr tf0
; --- 3: lage 2, omladdning
        mov tmod,#0x02
        mov th0,#0xF0
        mov tl0,#0xFE
        setb tr0
        nop
        nop
        nop
        clr tr0
        mov a,tl0
        lcall out               ; FE +4 -> F2
        clr tf0
; --- 4: lage 0, 13 bitar: TL 1F + TH FF slar runt
        mov tmod,#0x00
        mov th0,#0xFF
        mov tl0,#0x1F
        setb tr0
        clr tr0
        mov a,th0
        lcall out               ; 00
        mov a,tcon
        lcall out               ; 20
        clr tf0
; --- 6: lage 3: TL0 och TH0 var for sig, TH0 anvander TR1/TF1
        mov tmod,#0x03
        mov th0,#0xFF
        mov tl0,#0x10
        setb tr1
        clr tr1
        mov a,tcon
        lcall out               ; 80
        mov a,tl0
        lcall out               ; 10
        clr tf1
; --- 8: T0 raknar fallande flanker
        mov tmod,#0x05
        mov tl0,#0
        mov th0,#0
        setb tr0
        mov r0,#5
1$:     clr p1.2
        nop
        setb p1.2
        nop
        djnz r0,1$
        clr tr0
        mov a,tl0
        lcall out               ; 5
; --- 9: GATE: raknar bara nar INT0 ar hog
        mov tmod,#0x09
        mov tl0,#0
        clr p1.0
        nop
        nop
        setb tr0
        nop
        nop
        nop
        mov a,tl0
        clr tr0
        setb p1.0
        lcall out               ; 0
; --- 10: timeravbrott, flaggan slacks av hardvaran
        clr a
        mov r3,a
        mov r4,a
        mov r5,a
        mov r6,a
        mov r7,a
        mov tmod,#0x01
        mov th0,#0xFF
        mov tl0,#0xF8
        mov ie,#0x82
        setb tr0
        mov r0,#20
2$:     djnz r0,2$
        clr tr0
        mov a,r4
        lcall out               ; 1
        mov a,tcon
        lcall out               ; 00
; --- 12: prioritet: INT0 (hog) avbryter INT1 (lag)
        mov tcon,#0x05          ; bada flanktriggade
        mov ip,#0x01
        mov ie,#0x85
        clr p1.1
        nop
        nop
        nop
        nop
        setb p1.1
        mov r0,#20
3$:     djnz r0,3$
        mov a,r7
        lcall out               ; 1
        mov a,r5
        lcall out               ; 1: korde inne i INT1-rutinen
; --- 14: samma niva: INT0 far vanta tills INT1 ar klar
        mov ip,#0
        mov r7,#0
        mov r5,#0xAA
        clr p1.1
        nop
        nop
        nop
        nop
        setb p1.1
        mov r0,#20
4$:     djnz r0,4$
        mov a,r7
        lcall out               ; 1
        mov a,r5
        lcall out               ; 0
; --- 16: avstangt EA: inget avbrott, flaggan ligger kvar
        mov ie,#0x01
        mov r7,#0
        clr p1.0
        nop
        nop
        setb p1.0
        nop
        mov a,r7
        lcall out               ; 0
        mov a,tcon
        lcall out               ; 07
; --- 18: efter RETI och skrivning till IE ska en instruktion till hinna koras
        mov tcon,#0
        mov r4,#0
        mov r1,#0
        mov ie,#0x82
        setb tf0                ; begar avbrott fran program
        nop
        nop
        nop
        nop
        mov a,r4
        lcall out               ; 1
; --- 19: INC P1 laser latchen, MOV A,P1 pinnen (P3.2 halls lag av P1.0)
        mov ie,#0
        mov p3,#0xFF
        clr p1.0
        nop
        mov a,p3
        lcall out               ; FB
        orl p3,#0
        setb p1.0
        nop
        mov a,p3
        lcall out               ; FF: latchen skadades inte
; --- 21: JBC pa TF1
        setb tf1
        mov a,#1
        jbc tf1,5$
        clr a
5$:     lcall out               ; 1
        mov a,tcon
        lcall out               ; 00
; --- 23: INT0 halls lag (niva): exakt en instruktion far koras mellan avbrotten,
;         och en direkt efter skrivningen till IE
        mov tcon,#0
        mov r7,#0
        clr p1.0
        nop
        nop
        nop
        mov ie,#0x81
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        inc r1
        mov 0x30,r7             ; avbrottsrutinen andrar A, sa spara direkt
        mov ie,#0
        setb p1.0
        mov a,0x30
        lcall out               ; 8
; --- 24: klart
        mov a,#0x5A
        lcall out
        sjmp .
