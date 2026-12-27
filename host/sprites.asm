\ panos-beeb-host: sprites, drawn by the host on the B+'s shadow MODE 1 screen (MODE 129).
\
\ This runs at &A000 in the B+'s private RAM, the part of it whose code reads and writes the shadow screen at
\ &3000-&7FFF, and is called through the core with the private RAM paged in. The technique is Don't Dither!'s
\ (docs/architecture.md section 8 there): masked two-tone frames, the screen under each sprite saved before it is
\ drawn and put back before it moves, and each redraw delayed until the video beam won't reach it meanwhile.
\
\ Sprites are 12 by 12 pixels at any pixel position, drawn as 4 byte columns by 12 lines. A frame is 96 bytes:
\ the mask plane, 48 bytes, ones where the sprite is opaque, then the select plane, 48 bytes, ones where its ink
\ shows rather than its contrast ink; each plane is line by line, 4 bytes a line. The 32016 makes four frames of
\ each picture, shifted 0 to 3 pixels right, and picks the one for each sprite's x. It also writes the screen's
\ line addresses into line_lo and line_hi, and where each frame is into frame_lo and frame_hi.
\
\ A byte's colour is  contrast EOR ((contrast EOR ink) AND select), and it goes on the screen as
\ screen EOR ((screen EOR colour) AND mask). A restore puts back only the bits under the drawn frame's mask, so
\ sprites that share a byte column don't disturb each other. Sprites mustn't overlap, opaque pixel on opaque
\ pixel: each is redrawn on its own.
\
\ Calls, through the core's OSWORD &E3 with ROMSEL &80, parameters from +5:
\   &A000 init: set up the User VIA's timer 2, and forget all sprites, as if none were drawn; ink 3 on 0 for all
\   &A003 update: +5 the number of entries, 0 to 29, with bit 7 to wait for vertical sync first and restart the
\         beam timer, and bit 6 to race the beam; then 4 bytes an entry, redrawn in the order given:
\           +0  the sprite, 0 to 31, with bit 6 to hide it, and bit 7 bit 8 of x
\           +1  x, the left of its 16-pixel window, 0 to 307 (with bit 8 from +0)
\           +2  y, its top line, 0 to 244
\           +3  the frame
\         Give them in order of the lowest line each reaches, old or new, so that the beam is passed least.
\   &A006 colours: +5 the sprite, +6 its ink byte, +7 its contrast ink byte (&00, &0F, &F0 or &FF for colours 0-3)
\   &A009 forget: as if no sprite were drawn (after the screen is cleared)
\   &A00C checksum: +5 the first page and +6 the page after the last, of the screen; sends back the sum of their
\         bytes at +5 and +6
\ Then the addresses of the tables, from &A00F: line_lo, line_hi, frame_lo, frame_hi; and at &A017 the number of
\ sprites, at &A018 the number of frames.
\
\ Zero page: &78 to &8A. The core's &70 to &75 are kept.

OSBYTE = &FFF4
USER_VIA_T2_LOW = &FE68
USER_VIA_T2_HIGH = &FE69
USER_VIA_ACR = &FE6B
USER_VIA_IER = &FE6E

SPRITES = 32
FRAMES = 128
FRAME_PLANE = 48            \ bytes in a plane: 12 lines of 4

\ Beam timing, as in Don't Dither!. MODE 1 has 312 lines a field, the visible 256 from line 0, and vertical sync at
\ line 272. Timer 2 of the User VIA, restarted at &FFFF just after vertical sync, falls by 256 in each 4 lines (64
\ microseconds a line), so its high byte counts 4-line units: 78 a field, with vertical sync at unit 68.
BEAM_FIELD_UNITS = 78
BEAM_VSYNC_UNIT = 68
BEAM_REDRAW_UNITS = 14      \ a restore, save and draw: about 5,000 cycles, 10 units, and a margin

block = &70                 \ the core's: the parameter block
p = &78                     \ the screen address of a line of the sprite, at its first byte column
col8 = &7A                  \ two bytes: the sprite's first byte column times 8
line = &7C                  \ the next line to draw
contrast = &7D
xor = &7E
sprite = &7F
entry_y = &80               \ the next entry in the block
count = &81
flags = &82
top = &83                   \ the region to keep the beam out of, in units, then lines
bottom = &84
beam = &85
new_flags = &86             \ the entry being drawn
new_x = &87
new_y = &88
new_frame = &89
sum = &89                   \ two bytes, for checksum (&89 and &8A)

ORG &A000

.entry
    JMP init                \ +0
    JMP update              \ +3
    JMP colours             \ +6
    JMP forget              \ +9
    JMP checksum            \ +12
    EQUW line_lo, line_hi, frame_lo, frame_hi       \ +15
    EQUB SPRITES, FRAMES                            \ +23

\ init: the timer, the save buffers' addresses, colours, and forget.
.init
    LDA USER_VIA_ACR        \ ACR bit 5 clear: timer 2 counts clock cycles, one-shot
    AND #&DF
    STA USER_VIA_ACR
    LDA #&20                \ no interrupts from timer 2: only its count is read
    STA USER_VIA_IER
    LDA #LO(save_buffers)
    STA p
    LDA #HI(save_buffers)
    STA p + 1
    LDX #0
.init_loop
    LDA p
    STA save_lo, X
    CLC
    ADC #FRAME_PLANE
    STA p
    LDA p + 1
    STA save_hi, X
    ADC #0
    STA p + 1
    LDA #&00
    STA sprite_contrast, X
    LDA #&FF
    STA sprite_xor, X
    INX
    CPX #SPRITES
    BNE init_loop
    \ and forget

.forget
    LDA #0
    LDX #SPRITES - 1
.forget_loop
    STA drawn, X
    DEX
    BPL forget_loop
    RTS

.colours
    LDY #5
    LDA (block), Y
    TAX
    INY
    LDA (block), Y          \ ink
    INY
    EOR (block), Y          \ EOR contrast
    STA sprite_xor, X
    LDA (block), Y
    STA sprite_contrast, X
    RTS

.checksum
    LDY #6
    LDA (block), Y
    STA count               \ the page to stop at
    DEY
    LDA (block), Y
    STA p + 1
    LDA #0
    STA sum
    STA sum + 1
    STA p
    TAY
.checksum_loop
    LDA (p), Y
    CLC
    ADC sum
    STA sum
    BCC checksum_next
    INC sum + 1
.checksum_next
    INY
    BNE checksum_loop
    INC p + 1
    LDA p + 1
    CMP count
    BNE checksum_loop
    LDY #5
    LDA sum
    STA (block), Y
    INY
    LDA sum + 1
    STA (block), Y
    RTS

\ update: see the top.
.update
    LDY #5
    LDA (block), Y
    STA flags
    AND #&3F
    STA count
    BIT flags
    BPL update_entries
    PHP
    CLI                     \ the MOS counts vertical syncs by interrupt
    LDA #19                 \ wait for vertical sync
    JSR OSBYTE
    PLP
    JSR start_beam_timer
.update_entries
    LDA #6
    STA entry_y
.update_next
    LDA count
    BEQ update_done
    DEC count
    LDY entry_y
    LDA (block), Y
    STA new_flags
    AND #SPRITES - 1
    STA sprite
    INY
    LDA (block), Y
    STA new_x
    INY
    LDA (block), Y
    STA new_y
    INY
    LDA (block), Y
    STA new_frame
    INY
    STY entry_y
    BIT flags
    BVC update_redraw
    JSR region
    JSR wait_for_beam
.update_redraw
    LDX sprite
    LDA drawn, X
    BEQ update_draw
    JSR restore
.update_draw
    BIT new_flags
    BVS update_next         \ hidden: not drawn
    JSR save_and_draw
    JMP update_next
.update_done
    RTS

\ region: the lines the redraw of sprite X touches, old and new, as beam units in top and bottom, with a unit's
\ margin each side.
.region
    LDX sprite
    LDA new_y
    STA top
    STA bottom
    LDA drawn, X
    BEQ region_units
    LDA sprite_y, X
    CMP top
    BCS region_lower
    STA top
.region_lower
    CMP bottom
    BCC region_units
    STA bottom
.region_units
    LDA top
    LSR A
    LSR A
    BEQ region_top
    SEC
    SBC #1
.region_top
    STA top
    LDA bottom              \ (bottom + 12) / 4 + 1 = bottom / 4 + 4
    LSR A
    LSR A
    CLC
    ADC #4
    STA bottom
    RTS

.start_beam_timer
    LDA #&FF
    STA USER_VIA_T2_LOW
    STA USER_VIA_T2_HIGH    \ writing the high byte loads the count and starts it
    RTS

\ beam_unit: A = where the beam is, 0 to 77, in 4-line units from the top visible line.
.beam_unit
    LDA #&FF
    SEC
    SBC USER_VIA_T2_HIGH
    CLC
    ADC #BEAM_VSYNC_UNIT
.beam_unit_wrap
    CMP #BEAM_FIELD_UNITS
    BCC beam_unit_done
    SBC #BEAM_FIELD_UNITS
    JMP beam_unit_wrap
.beam_unit_done
    RTS

\ wait_for_beam: until the beam is outside top to bottom, and won't reach top within BEAM_REDRAW_UNITS.
.wait_for_beam
    JSR beam_unit
    STA beam
    CMP top
    BCC wait_for_beam_outside
    LDA bottom
    CMP beam
    BCS wait_for_beam
.wait_for_beam_outside
    LDA top
    SEC
    SBC beam
    BCS wait_for_beam_distance
    ADC #BEAM_FIELD_UNITS
.wait_for_beam_distance
    CMP #BEAM_REDRAW_UNITS + 1
    BCC wait_for_beam
    RTS

\ line_pointer: p = the screen address of line `line`, at the sprite's first byte column; then the next line.
.line_pointer
    LDY line
    LDA line_lo, Y
    CLC
    ADC col8
    STA p
    LDA line_hi, Y
    ADC col8 + 1
    STA p + 1
    INC line
    RTS

\ restore: put back the screen under sprite X, under the mask of the frame it was drawn with. The 4 byte columns
\ of each line are written out, each with its own copies of the addresses that are patched in (PATCHED).
.restore
    LDA #0
    STA drawn, X
    LDA save_lo, X
    STA restore_load_0 + 1    \ PATCHED below: the save buffer
    STA restore_load_1 + 1
    STA restore_load_2 + 1
    STA restore_load_3 + 1
    LDA save_hi, X
    STA restore_load_0 + 2
    STA restore_load_1 + 2
    STA restore_load_2 + 2
    STA restore_load_3 + 2
    LDY sprite_frame, X
    LDA frame_lo, Y
    STA restore_mask_0 + 1    \ PATCHED below: the mask plane
    STA restore_mask_1 + 1
    STA restore_mask_2 + 1
    STA restore_mask_3 + 1
    LDA frame_hi, Y
    STA restore_mask_0 + 2
    STA restore_mask_1 + 2
    STA restore_mask_2 + 2
    STA restore_mask_3 + 2
    LDA sprite_col8_lo, X
    STA col8
    LDA sprite_col8_hi, X
    STA col8 + 1
    LDA sprite_y, X
    STA line
    LDX #0
.restore_line
    JSR line_pointer
    LDY #0
.restore_load_0
    LDA &FFFF, X
    EOR (p), Y
.restore_mask_0
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #8
.restore_load_1
    LDA &FFFF, X
    EOR (p), Y
.restore_mask_1
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #16
.restore_load_2
    LDA &FFFF, X
    EOR (p), Y
.restore_mask_2
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #24
.restore_load_3
    LDA &FFFF, X
    EOR (p), Y
.restore_mask_3
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    CPX #FRAME_PLANE
    BNE restore_line
    RTS

\ save_and_draw: draw sprite `sprite` at the entry's place and frame, saving the screen under it first.
.save_and_draw
    LDX sprite
    LDA #1
    STA drawn, X
    LDA new_y
    STA sprite_y, X
    STA line
    LDY new_frame
    TYA
    STA sprite_frame, X
    LDA frame_lo, Y
    STA draw_mask_0 + 1    \ PATCHED below: the mask plane
    STA draw_mask_1 + 1
    STA draw_mask_2 + 1
    STA draw_mask_3 + 1
    LDA frame_hi, Y
    STA draw_mask_0 + 2
    STA draw_mask_1 + 2
    STA draw_mask_2 + 2
    STA draw_mask_3 + 2
    LDA frame_lo, Y         \ the select plane follows the mask plane
    CLC
    ADC #FRAME_PLANE
    STA draw_select_0 + 1
    STA draw_select_1 + 1
    STA draw_select_2 + 1
    STA draw_select_3 + 1
    LDA frame_hi, Y
    ADC #0
    STA draw_select_0 + 2
    STA draw_select_1 + 2
    STA draw_select_2 + 2
    STA draw_select_3 + 2
    LDA save_lo, X
    STA draw_save_0 + 1    \ PATCHED below: the save buffer
    STA draw_save_1 + 1
    STA draw_save_2 + 1
    STA draw_save_3 + 1
    LDA save_hi, X
    STA draw_save_0 + 2
    STA draw_save_1 + 2
    STA draw_save_2 + 2
    STA draw_save_3 + 2
    LDA sprite_contrast, X
    STA contrast
    LDA sprite_xor, X
    STA xor
    LDA new_flags           \ col8 = (x AND &1FC) * 2, with bit 8 of x from bit 7 of the flags
    ASL A
    LDA #0
    ROL A
    STA col8 + 1
    LDA new_x
    AND #&FC
    ASL A
    STA col8
    ROL col8 + 1
    STA sprite_col8_lo, X
    LDA col8 + 1
    STA sprite_col8_hi, X
    LDX #0
.draw_line
    JSR line_pointer
    LDY #0
    LDA (p), Y
.draw_save_0
    STA &FFFF, X
.draw_select_0
    LDA &FFFF, X
    AND xor
    EOR contrast
    EOR (p), Y
.draw_mask_0
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #8
    LDA (p), Y
.draw_save_1
    STA &FFFF, X
.draw_select_1
    LDA &FFFF, X
    AND xor
    EOR contrast
    EOR (p), Y
.draw_mask_1
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #16
    LDA (p), Y
.draw_save_2
    STA &FFFF, X
.draw_select_2
    LDA &FFFF, X
    AND xor
    EOR contrast
    EOR (p), Y
.draw_mask_2
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    LDY #24
    LDA (p), Y
.draw_save_3
    STA &FFFF, X
.draw_select_3
    LDA &FFFF, X
    AND xor
    EOR contrast
    EOR (p), Y
.draw_mask_3
    AND &FFFF, X
    EOR (p), Y
    STA (p), Y
    INX
    CPX #FRAME_PLANE
    BEQ draw_done
    JMP draw_line
.draw_done
    RTS
.code_end

\ Each sprite's state
.drawn              SKIP SPRITES
.sprite_y           SKIP SPRITES
.sprite_frame       SKIP SPRITES
.sprite_col8_lo     SKIP SPRITES
.sprite_col8_hi     SKIP SPRITES
.sprite_contrast    SKIP SPRITES
.sprite_xor         SKIP SPRITES
.save_lo            SKIP SPRITES
.save_hi            SKIP SPRITES
.frame_lo           SKIP FRAMES
.frame_hi           SKIP FRAMES
ALIGN &100
.line_lo            SKIP 256
.line_hi            SKIP 256
.save_buffers       SKIP SPRITES * FRAME_PLANE
.end

ASSERT end <= &B000

SAVE "sprites.bin", entry, code_end
