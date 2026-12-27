\ The shadow probe's code in main memory (tests/shadow.c). Each routine is called through the core's OSWORD &E3,
\ with X and Y pointing at the block; its parameters start at +4.
\
\ The B+'s 12 KB of private RAM is paged in at &8000-&AFFF by bit 7 of ROMSEL, &FE30, whose copy the MOS keeps
\ at &F4. Interrupts are off while it is paged in, so nothing pages a ROM over it meanwhile.

ROMSEL = &FE30
ROMSEL_COPY = &F4
COPY_FROM = &2700           \ where the C side puts code to copy into the private RAM

block = &70
pointer = &72
count = &74

ORG &2500

    JMP survey              \ +0
    JMP write_main          \ +3
    JMP read_main           \ +6
    JMP copy_to_private     \ +9
    JMP call_private        \ +12

\ survey: for each page of the private RAM, &80 to &AF, the number of bytes that are not zero (255 for 255 or
\ 256), at +4 to +51.
.survey
    SEI
    LDA ROMSEL_COPY
    PHA
    ORA #&80
    STA ROMSEL_COPY
    STA ROMSEL
    LDA #&80
    STA pointer + 1
    LDA #0
    STA pointer
    LDX #4                  \ where the next count goes in the block
.survey_page
    LDA #0
    STA count
    LDY #0
.survey_byte
    LDA (pointer), Y
    BEQ survey_zero
    INC count
    BNE survey_zero
    DEC count               \ 256 becomes 255
.survey_zero
    INY
    BNE survey_byte
    TXA
    TAY
    LDA count
    STA (block), Y
    INX
    INC pointer + 1
    LDA pointer + 1
    CMP #&B0
    BNE survey_page
    PLA
    STA ROMSEL_COPY
    STA ROMSEL
    CLI
    RTS

\ write_main: fill &3000-&30FF with the byte at +4, from code in main memory.
.write_main
    LDY #4
    LDA (block), Y
    LDX #0
.write_main_loop
    STA &3000, X
    INX
    BNE write_main_loop
    RTS

\ read_main: the first 64 bytes from &3000 into +4 onwards, from code in main memory.
.read_main
    LDX #0
    LDY #4
.read_main_loop
    LDA &3000, X
    STA (block), Y
    INX
    INY
    CPY #4 + 64
    BNE read_main_loop
    RTS

\ copy_to_private: copy the number of bytes at +4 from COPY_FROM to &A000 in the private RAM.
.copy_to_private
    LDY #4
    LDA (block), Y
    STA count
    SEI
    LDA ROMSEL_COPY
    PHA
    ORA #&80
    STA ROMSEL_COPY
    STA ROMSEL
    LDY #0
.copy_loop
    LDA COPY_FROM, Y
    STA &A000, Y
    INY
    CPY count
    BNE copy_loop
    PLA
    STA ROMSEL_COPY
    STA ROMSEL
    CLI
    RTS

\ call_private: call &A000 plus the offset at +4, with the private RAM paged in; X and Y still point at the block.
.call_private
    LDY #4
    LDA (block), Y
    STA call_target + 1     \ the low byte of the JSR below
    SEI
    LDA ROMSEL_COPY
    PHA
    ORA #&80
    STA ROMSEL_COPY
    STA ROMSEL
    LDX block
    LDY block + 1
.call_target
    JSR &A000
    PLA
    STA ROMSEL_COPY
    STA ROMSEL
    CLI
    RTS
.end

SAVE "shadow_main.bin", &2500, end
