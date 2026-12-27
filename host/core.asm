\ panos-beeb-host: the core, in the BBC Micro host's memory.
\
\ It answers OSWORD &E0 to &E5 through USERV, and passes any other user call on to the handler it replaced. The
\ Tube host gives each call its parameter block with X and Y pointing at it:
\
\   +0   the number of bytes sent, counting these two
\   +1   the number of bytes to send back, counting these two
\   +2   the call's own parameters
\
\ Write, read and call work at an address, in a bank. Their parameters are:
\
\   +2   the address, low byte first
\   +4   the bank: a ROMSEL value to page in meanwhile, or &FF to leave things as they are
\   +5   the bytes to write, or read, or the routine's own parameters
\
\ Banks. &8000-&BFFF shows one of 16 sideways banks at a time, ROM or RAM, chosen by the low 4 bits of ROMSEL at
\ &FE30; the MOS keeps a copy of what it last wrote there at &F4. On the B+ and the Master, bit 7 of ROMSEL also
\ lays private RAM over the bottom of that space: 12 KB at &8000-&AFFF on the B+, 4 KB at &8000-&8FFF on the
\ Master. The core pages a bank in by writing &F4 before &FE30, as the MOS does, so that an interrupt which pages a
\ ROM in to offer it a service call pages this bank back as it returns; and afterwards it puts back what was there.
\
\ Assemble with BeebAsm: beebasm -D BASE=&0A00 -i core.asm (tools/assemble-host.py does it). It must fit in page
\ &0A: page &0B holds the function keys.
\
\ The first bytes are at fixed offsets, for the library on the 32016 to find:
\   +0   JMP to the handler
\   +3   the USERV that this core replaced (two bytes)
\   +5   'B', 'H', the version, and where the core is (two bytes)
\
\ Zero page: &70 to &75.

OSBYTE = &FFF4
ROMSEL = &FE30
ROMSEL_COPY = &F4

block = &70                 \ the parameter block
pointer = &72               \ the address a call works on, or a routine to call
end_y = &74                 \ where a copy stops
saved_bank = &75            \ what ROMSEL held before the call

VERSION = 2
FIRST = &E0                 \ the first OSWORD answered here
COUNT = 6
DATA = 5                    \ where the bytes start, for write, read and call

ORG BASE

.entry
    JMP handler
.old_userv
    EQUW 0
.signature
    EQUS "BH"
    EQUB VERSION
    EQUW entry

.handler
    CMP #FIRST
    BCC chain
    CMP #FIRST + COUNT
    BCS chain
    STX block
    STY block + 1
    SEC
    SBC #FIRST
    ASL A
    TAX
    LDA table + 1, X        \ RTS to (the routine's address less 1)
    PHA
    LDA table, X
    PHA
    RTS

.chain
    JMP (old_userv)

.table
    EQUW identify - 1, write - 1, read - 1, call - 1, osbyte - 1, run - 1

\ &E0: who is here. Sends back +2 'B', +3 'H', +4 the version, +5 and +6 where the core is.
.identify
    LDY #6
.identify_loop
    LDA signature - 2, Y
    STA (block), Y
    DEY
    CPY #2
    BCS identify_loop
    RTS

\ Page in the bank at +4, keeping what was there; then pointer = the address at +2 and +3, less DATA, so that
\ (pointer), Y with Y from DATA starts at the address.
.prepare
    LDA ROMSEL_COPY
    STA saved_bank
    LDY #4
    LDA (block), Y
    CMP #&FF
    BEQ prepare_address
    JSR select
.prepare_address
    LDY #2
    LDA (block), Y
    SEC
    SBC #DATA
    STA pointer
    INY
    LDA (block), Y
    SBC #0
    STA pointer + 1
    RTS

\ &E1: write the bytes from +5 to the end of what was sent.
.write
    JSR prepare
    LDY #0
    LDA (block), Y
    STA end_y
    LDY #DATA
.write_loop
    CPY end_y
    BCS page_out
    LDA (block), Y
    STA (pointer), Y
    INY
    BNE write_loop

\ Put back the bank that was paged in before the call.
.page_out
    LDA saved_bank
.select                     \ page in the ROMSEL value in A
    PHP
    SEI
    STA ROMSEL_COPY
    STA ROMSEL
    PLP
    RTS

\ &E2: read bytes into +5 to the end of what is sent back.
.read
    JSR prepare
    LDY #1
    LDA (block), Y
    STA end_y
    LDY #DATA
.read_loop
    CPY end_y
    BCS page_out
    LDA (pointer), Y
    STA (block), Y
    INY
    BNE read_loop

\ &E3: call the routine at the address, with X and Y pointing at the block, as for any OSWORD; its own parameters
\ start at +5. A routine called this way mustn't change saved_bank.
.call
    JSR prepare
    LDY #2
    LDA (block), Y
    STA pointer
    INY
    LDA (block), Y
    STA pointer + 1
    JSR call_pointer
    JMP page_out
.call_pointer
    LDX block
    LDY block + 1
    JMP (pointer)

\ &E5: run the code sent at +2, in the block itself, with X and Y pointing at the block. It must work wherever it
\ is put, and leaves what it sends back after itself.
.run
    LDA block
    CLC
    ADC #2
    STA pointer
    LDA block + 1
    ADC #0
    STA pointer + 1
    JMP call_pointer

\ &E4: OSBYTE in the host, unfiltered by the second processor: +2 A, +3 X, +4 Y. Sends back +3 X, +4 Y, and +5
\ the flags, with carry in bit 0.
.osbyte
    LDY #4
    LDA (block), Y
    STA end_y
    LDY #3
    LDA (block), Y
    TAX
    LDY #2
    LDA (block), Y
    LDY end_y
    JSR OSBYTE
    PHP
    STY end_y
    TXA
    LDY #3
    STA (block), Y
    INY
    LDA end_y
    STA (block), Y
    INY
    PLA
    STA (block), Y
    RTS
.end

ASSERT end <= (BASE AND &FF00) + &100

SAVE "core.bin", entry, end
