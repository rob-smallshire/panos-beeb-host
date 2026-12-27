\ The shadow probe's code for &A000, in the B+'s private RAM (tests/shadow.c). If code there reaches the shadow
\ screen, as the MOS's VDU code at &C000-&DFFF does, these write and read the screen while main memory's &3000 is
\ left alone. Called through the core with the private RAM paged in, with X and Y pointing at the block.

block = &70

ORG &A000

    JMP write_shadow        \ +0
    JMP read_shadow         \ +3

\ write_shadow: fill &3000-&30FF with the byte at +5.
.write_shadow
    LDY #5
    LDA (block), Y
    LDX #0
.write_loop
    STA &3000, X
    INX
    BNE write_loop
    RTS

\ read_shadow: the first 64 bytes from &3000 into +5 onwards.
.read_shadow
    LDX #0
    LDY #5
.read_loop
    LDA &3000, X
    STA (block), Y
    INX
    INY
    CPY #5 + 64
    BNE read_loop
    RTS
.end

SAVE "shadow_private.bin", &A000, end
