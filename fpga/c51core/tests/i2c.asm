; I2C genom hela CPU:n, avbrottsstyrt med hopptabell pa S1STA:
; skriv A1 B2 till adress 10h i ett minne pa 50h, las tillbaka med upprepad START,
; och anropa sist en adress som ingen svarar pa.
; XRAM: alla statuskoder i ordning, de lasta byten A1 B2, sedan 08 20 och 5A.
        .area CODE (ABS)
        S1CON = 0xD8
        S1STA = 0xD9
        S1DAT = 0xDA
        SI    = 0xDB            ; bitadress S1CON.3
        STO   = 0xDC
        STA   = 0xDD
        .org 0x0000
        ljmp start
        .org 0x002B             ; SIO1
        push psw
        push acc
        push dpl
        push dph
        mov a,S1STA
        mov @r0,a               ; logga status
        inc r0
        mov dptr,#jump          ; status ar en multipel av 8
        rr a
        rr a                    ; *2 = en AJMP per status
        jmp @a+dptr
jump:   ajmp bad                ; 00
        ajmp t08
        ajmp t08                ; 10
        ajmp t18
        ajmp stop               ; 20
        ajmp t18                ; 28
        ajmp stop               ; 30
        ajmp bad                ; 38
        ajmp t40
        ajmp stop               ; 48
        ajmp t50
        ajmp t58
bad:    sjmp .
t08:    mov a,r1                ; adressen ligger i R1
        mov S1DAT,a
        mov S1CON,#0xC5
        sjmp done
t18:    mov a,r3                ; byte kvar att skicka?
        jz t18e
        dec r3
        mov a,r2
        mov dptr,#data
        movc a,@a+dptr
        inc r2
        mov S1DAT,a
        mov S1CON,#0xC5
        sjmp done
t18e:   jb 0x00,rep             ; upprepad START i stallet for STOP?
stop:   mov S1CON,#0xD5
        setb 0x01               ; klart
        sjmp done
rep:    clr 0x00
        mov r1,#0xA1
        mov S1CON,#0xE5
        sjmp done
t40:    mov S1CON,#0xC5         ; ACK:a forsta byten, precis som i REGO600
        sjmp done
t50:    mov 0x60,S1DAT
        mov S1CON,#0xC1         ; NACK:a nasta
        sjmp done
t58:    mov 0x61,S1DAT
        sjmp stop
done:   pop dph
        pop dpl
        pop acc
        pop psw
        reti

go:     clr 0x01
        setb STA
1$:     jnb 0x01,1$
        ret

start:  mov sp,#0x70
        mov r0,#0x30
        mov 0x20,#0
        mov S1CON,#0xC5         ; fosc/120, ENS1, AA
        mov ie,#0xA0
        mov r1,#0xA0            ; skriv: minnesadress, A1, B2
        mov r2,#0
        mov r3,#3
        acall go
        mov r1,#0xA0            ; satt minnesadress, upprepad START, las tva
        mov r2,#0
        mov r3,#1
        setb 0x00
        acall go
        mov @r0,0x60
        inc r0
        mov @r0,0x61
        inc r0
        mov r1,#0x44            ; ingen svarar
        acall go
        mov @r0,#0x5A
        mov dptr,#0
        mov r0,#0x30
2$:     mov a,@r0
        movx @dptr,a
        inc dptr
        inc r0
        cjne r0,#0x41,2$
        sjmp .
data:   .db 0x10,0xA1,0xB2
