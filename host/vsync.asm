\ panos-beeb-host: the vertical sync event handler, in main memory, for sprites that move on their own.
\
\ The MOS calls EVNTV with interrupts off, from its interrupt handler, with A the event's number, and whatever ROM
\ happens to be paged in. For event 4, vertical sync, this pages in the B+'s private RAM and calls the sprites'
\ field routine there (host/sprites.asm), then puts back the bank and the registers; every event goes on to the
\ handler this one replaced. It must be in main memory, which every bank leaves in place. Until the library can
\ allocate host memory, it is at &2500, the bottom of the memory the language would have.
\
\   +0  the EVNTV that this replaced (two bytes)
\   +2  the handler: EVNTV points here

ROMSEL = &FE30
ROMSEL_COPY = &F4
FIELD = &A012               \ the sprites' field routine
VSYNC_EVENT = 4

ORG &2500

.old_evntv
    EQUW 0
.handler
    PHP
    CMP #VSYNC_EVENT
    BNE chain
    PHA
    TXA
    PHA
    TYA
    PHA
    LDA ROMSEL_COPY
    PHA
    ORA #&80                \ the private RAM, over the bank that was paged in
    STA ROMSEL_COPY
    STA ROMSEL
    JSR FIELD
    PLA
    STA ROMSEL_COPY
    STA ROMSEL
    PLA
    TAY
    PLA
    TAX
    PLA
.chain
    PLP
    JMP (old_evntv)
.end

SAVE "vsync.bin", old_evntv, end
