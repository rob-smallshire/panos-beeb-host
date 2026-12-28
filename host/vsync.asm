\ panos-beeb-host: the vertical sync event handler, in main memory, which calls a routine in the host at each
\ vertical sync (bh_vsync_start in include/beebhost.h).
\
\ The MOS calls EVNTV with interrupts off, from its interrupt handler, with A the event's number, and whatever ROM
\ happens to be paged in. For event 4, vertical sync, this pages in the routine's bank, if it has one, and calls
\ the routine, then puts back the bank and the registers; every event goes on to the handler this one replaced. It
\ must be in main memory, which every bank leaves in place. Until the library can allocate host memory, it is at
\ &2500, the bottom of the memory the language would have.
\
\   +0  the EVNTV that this replaced (two bytes)
\   +2  the routine (two bytes)
\   +4  the routine's bank: the ROMSEL value to page in for it, or &FF for none
\   +5  the handler: EVNTV points here

ROMSEL = &FE30
ROMSEL_COPY = &F4
VSYNC_EVENT = 4
NO_BANK = &FF

ORG &2500

.old_evntv
    EQUW 0
.routine
    EQUW 0
.bank
    EQUB NO_BANK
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
    LDA bank
    CMP #NO_BANK
    BEQ call
    STA ROMSEL_COPY
    STA ROMSEL
.call
    JSR call_routine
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
.call_routine
    JMP (routine)
.end

SAVE "vsync.bin", old_evntv, end
