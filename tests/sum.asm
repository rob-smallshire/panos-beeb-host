\ For tests/basic.c: adds up the bytes of its parameters, from +5 to the end of what was sent, and sends back the
\ sum at +5 and +6, low byte first. It works at any address.

block = &70                 \ the core keeps the block's address here
sum = &76
end_y = &74

ORG &1000

.start
    LDY #0
    LDA (block), Y
    STA end_y
    LDA #0
    STA sum
    STA sum + 1
    LDY #5
.add
    CPY end_y
    BCS done
    LDA (block), Y
    CLC
    ADC sum
    STA sum
    BCC next
    INC sum + 1
.next
    INY
    BNE add
.done
    LDY #5
    LDA sum
    STA (block), Y
    INY
    LDA sum + 1
    STA (block), Y
    RTS
.end

SAVE "sum.bin", start, end
