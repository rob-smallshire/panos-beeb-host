\ panos-beeb-host: the core, in the BBC Micro host's memory.
\
\ It answers OSWORD &E0 to &E4 through USERV, and passes any other user call on to the handler it replaced. The
\ Tube host gives each call its parameter block with X and Y pointing at it:
\
\   +0   the number of bytes sent, counting these two
\   +1   the number of bytes to send back, counting these two
\   +2   the call's own parameters
\
\ Assemble with BeebAsm: beebasm -D BASE=&0A00 -i core.asm (tools/assemble-host.py does it).
\
\ The first bytes are at fixed offsets, for the library on the 32016 to find:
\   +0   JMP to the handler
\   +3   the USERV that this core replaced (two bytes)
\   +5   'B', 'H', and the version

OSBYTE = &FFF4

block = &70                 \ the parameter block
pointer = &72               \ the address a call works on, or a routine to call
end_y = &74                 \ where a copy stops

VERSION = 1
FIRST = &E0                 \ the first OSWORD answered here
COUNT = 5

ORG BASE

.entry
    JMP handler
.old_userv
    EQUW 0
.signature
    EQUS "BH"
    EQUB VERSION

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
    EQUW identify - 1, write - 1, read - 1, call - 1, osbyte - 1

\ &E0: who is here. Sends back +2 'B', +3 'H', +4 the version, +5 and +6 where the core is.
.identify
    LDY #2
    LDA #'B'
    STA (block), Y
    INY
    LDA #'H'
    STA (block), Y
    INY
    LDA #VERSION
    STA (block), Y
    INY
    LDA #LO(entry)
    STA (block), Y
    INY
    LDA #HI(entry)
    STA (block), Y
    RTS

\ pointer = the address at +2 and +3, less 4, so that (pointer), Y with Y from 4 starts at the address
.address_less_4
    LDY #2
    LDA (block), Y
    SEC
    SBC #4
    STA pointer
    INY
    LDA (block), Y
    SBC #0
    STA pointer + 1
    RTS

\ &E1: write the bytes from +4 to the end of what was sent, at the address at +2 and +3.
.write
    JSR address_less_4
    LDY #0
    LDA (block), Y
    STA end_y
    LDY #4
.write_loop
    CPY end_y
    BCS write_done
    LDA (block), Y
    STA (pointer), Y
    INY
    BNE write_loop
.write_done
    RTS

\ &E2: read bytes from the address at +2 and +3 into +4 to the end of what is sent back.
.read
    JSR address_less_4
    LDY #1
    LDA (block), Y
    STA end_y
    LDY #4
.read_loop
    CPY end_y
    BCS read_done
    LDA (pointer), Y
    STA (block), Y
    INY
    BNE read_loop
.read_done
    RTS

\ &E3: call the routine at the address at +2 and +3, with X and Y pointing at the block, as for any OSWORD. Its
\ own parameters start at +4.
.call
    LDY #2
    LDA (block), Y
    STA pointer
    INY
    LDA (block), Y
    STA pointer + 1
    LDX block
    LDY block + 1
    JMP (pointer)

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

SAVE "core.bin", entry, end
