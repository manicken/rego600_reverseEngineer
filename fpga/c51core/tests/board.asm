; Minneskopplingen pa REGO600-kortet: 29F040 pa P4.0, 62256 pa P4.2,
; A16 = P3.3, A17 = P3.5, A18 = P3.4. Flashen innehaller bank*16 + (adress & 15).
; Resultat skrivs i RAM fran adress 0.
        .area CODE (ABS)
        P4 = 0xC0
        P4_0 = 0xC0
        P4_2 = 0xC2
        .org 0x0000
        mov sp,#0x40
        mov r0,#0x30            ; resultaten samlas i internt RAM
        mov a,P4                ; reset: allt ar 1, inget valt
        lcall save              ; FF
        clr P4_2                ; RAM: skriv och las tillbaka via DPTR
        mov dptr,#0x7A55
        mov a,#0xC3
        movx @dptr,a
        clr a
        movx a,@dptr
        lcall save              ; C3
        mov p2,#0x7A            ; samma cell via @Ri, P2 ar hog adressbyte
        mov r1,#0x55
        movx a,@r1
        lcall save              ; C3
        inc a
        movx @r1,a
        movx a,@dptr
        lcall save              ; C4
        setb P4_2
        clr P4_0                ; flash
        mov dptr,#0x1237
        clr p3.3
        clr p3.5
        clr p3.4
        movx a,@dptr
        lcall save              ; 07
        setb p3.3
        movx a,@dptr
        lcall save              ; 17
        setb p3.5
        movx a,@dptr
        lcall save              ; 37
        clr p3.3
        setb p3.4
        movx a,@dptr
        lcall save              ; 67
        setb P4_0
        clr P4_2
        movx a,@dptr            ; tillbaka i RAM: cellen ar orord
        lcall save              ; 00
        mov dptr,#table         ; MOVC gar via PSEN aven nar RAM ar valt
        mov a,#2
        movc a,@a+dptr
        lcall save              ; 33
        mov a,#0x5A
        lcall save
        mov dptr,#0             ; skriv ut
        mov r1,#0x30
1$:     mov a,@r1
        movx @dptr,a
        inc dptr
        inc r1
        cjne r1,#0x3B,1$
        sjmp .
save:   mov @r0,a
        inc r0
        ret
table:  .db 0x11,0x22,0x33
