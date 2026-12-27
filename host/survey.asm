\ panos-beeb-host: which banks are RAM. The library sends this to the core's OSWORD &E5, which runs it in the
\ parameter block itself, so it works wherever it is put and needs no host memory of its own.
\
\ It writes each bank's number at TEST in it, banks 0 to 15 in turn, then reads TEST back in each. A RAM bank reads
\ its own number, unless a later bank is the same RAM seen again (a machine that decodes fewer than 16 banks); a ROM,
\ or an empty socket, reads something else. Then it tries the private RAM: it writes the byte at TEST in bank 0
\ inverted at TEST with ROMSEL &80, reads it back, and reads bank 0 again. Private RAM reads back the inverse of
\ bank 0's byte; where ROMSEL &80 is only bank 0 again, the two are the same; where it is a ROM, they are too. Every byte is put back as it was, with interrupts off meanwhile, so that no ROM
\ runs with its byte changed.
\
\ What it sends back follows the code in the block, at +2 + its length:
\   +0 to +15   what TEST read in banks 0 to 15
\   +16         TEST with ROMSEL &80, after writing bank 0's TEST there inverted
\   +17         TEST in bank 0 after that
\
\ Zero page: the core's &70 and &71, the block, and &78 to &87.

ROMSEL = &FE30
ROMSEL_COPY = &F4
TEST = &8FFE                \ in the private RAM on the B+ and the Master, and in no ROM's header

block = &70
saved_bytes = &78           \ 16 bytes: each bank's TEST byte


ORG &1000

.start
    PHP
    SEI
    LDA ROMSEL_COPY
    PHA
    LDX #0
.mark
    STX ROMSEL              \ interrupts are off: the MOS's copy can wait until the end
    LDA TEST
    STA saved_bytes, X
    STX TEST
    INX
    CPX #16
    BNE mark
    LDX #0
    LDY #RESULTS
.look
    STX ROMSEL              \ interrupts are off: the MOS's copy can wait until the end
    LDA TEST
    STA (block), Y
    INY
    INX
    CPX #16
    BNE look
    LDX #15
.restore                    \ last to first, so that a bank seen twice ends with what it held at the start
    STX ROMSEL              \ interrupts are off: the MOS's copy can wait until the end
    LDA saved_bytes, X
    STA TEST
    DEX
    BPL restore
    \ Bank 0 is paged in now, and Y is RESULTS + 16
    LDA TEST
    TAX
    LDA #&80
    STA ROMSEL
    LDA TEST
    PHA
    TXA
    EOR #&FF
    STA TEST
    LDA TEST
    STA (block), Y
    LDA #0
    STA ROMSEL
    LDA TEST
    INY
    STA (block), Y
    LDA #&80
    STA ROMSEL
    PLA
    STA TEST
    PLA
    STA ROMSEL_COPY
    STA ROMSEL
    PLP
    RTS
.end

RESULTS = 2 + end - start   \ where the results go in the block
ASSERT RESULTS + 18 <= 128

SAVE "survey.bin", start, end
