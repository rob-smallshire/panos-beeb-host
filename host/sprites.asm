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
\   &A00F targets: +5 the number of entries, 0 to 24, with bit 7 if they begin a new tick of the simulation; then 5
\         bytes an entry:
\           +0  the sprite, with bit 7 bit 8 of x, bit 6 to hide it, and bit 5 to put it there at once
\           +1  x, +2 y, as for update
\           +3  the picture (its frames are 4 * picture to 4 * picture + 3, for x's shift)
\           +4  the number of fields to get there in, 1 to 255, or 0 for the number predicted
\         The sprite moves from where it is now, in a straight line, by the same step each field. A sprite's first
\         target puts it there at once.
\   &A012 field: called by the vertical sync event handler (host/vsync.asm) with the private RAM paged in; moves
\         and redraws the sprites, with interrupts on
\   &A015 status: sends back +5 and +6 the fields counted, +7 fields skipped because a call was drawing, +8 fields
\         missed because the last frame's drawing was still going (or "overruns"), +9 and +10 the predicted fields between ticks, in
\         sixteenths, +11 the fields between the last two ticks, +12 how long the last field's work took and +13
\         the longest, in 256-microsecond units (78 to a field), +14 redraws left to the next field for want of time
\
\ A frame starts no redraw within BUDGET_MARGIN units of the next frame's turn, so that it is done in time: what is
\ left is marked late, and goes first next frame. Under load, then, some sprites are redrawn every other frame.
\   &A018 rate: +5 the fields a frame, 1 to 3: field moves and redraws the sprites at one vertical sync in that many,
\         stepping them that many steps. 2 by default: 25 frames a second, which gives a frame time to redraw 14 or
\         so sprites, where one field gives time for 8.
\ Then the addresses of the tables, from &A01B: line_lo, line_hi, frame_lo, frame_hi; and at &A023 the number of
\ sprites, at &A024 the number of frames.
\
\ Moving on its own. Once the vertical sync event calls field, the host moves each sprite towards its target by a
\ step each field, in sixteenths of a pixel, and redraws those whose place or picture changed, in order of the
\ lowest line each reaches, each when the beam is out of its way. It counts the fields between ticks, the target
\ batches marked as beginning one, and keeps a running prediction of the next: each interval moves it a quarter
\ of the way. A target given 0 fields takes the prediction. Field runs with interrupts on, so that the clock,
\ keyboard and sound go on meanwhile; it saves the MOS's copy of the interrupted A (&FC), and the zero page it
\ uses, and won't run twice at once. While update is drawing, field skips its turn.
\
\ Zero page: &78 to &8A. The core's &70 to &75 are kept. Field saves and restores what it uses.

OSBYTE = &FFF4
USER_VIA_T2_LOW = &FE68
USER_VIA_T2_HIGH = &FE69
USER_VIA_ACR = &FE6B
USER_VIA_IER = &FE6E

SPRITES = 32
FRAMES = 64                 \ 16 pictures of 4 frames, at &8000-&97FF
SAVE_BUFFERS = &9800        \ 48 bytes a sprite, &9800-&9DFF
SYSTEM_VIA_IFR = &FE4D
MOS_A_COPY = &FC            \ where the MOS's interrupt handler keeps the interrupted A
FRAME_PLANE = 48            \ bytes in a plane: 12 lines of 4

\ Beam timing, as in Don't Dither!. MODE 1 has 312 lines a field, the visible 256 from line 0, and vertical sync at
\ line 272. Timer 2 of the User VIA, restarted at &FFFF just after vertical sync, falls by 256 in each 4 lines (64
\ microseconds a line), so its high byte counts 4-line units: 78 a field, with vertical sync at unit 68.
BEAM_FIELD_UNITS = 78
BEAM_VSYNC_UNIT = 68
BEAM_REDRAW_UNITS = 14      \ a restore, save and draw: about 4,500 cycles, 9 units, and a margin
BUDGET_MARGIN = 14          \ a redraw takes up to 12 units: none starts within this of the next redraw's turn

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
tmp = &8A
\ targets' working space, over the drawing's, which field keeps
target_x = &78              \ two bytes each: the target in sixteenths of a pixel
target_y = &7A
num = &7C                   \ two bytes: what is divided
den = &7E                   \ the fields to get there in
rem = &83
sign = &84
step_x_lo = &85
step_x_hi = &8A
step_y_lo = &87             \ over new_x and new_y, once target_x and target_y are made
step_y_hi = &88
\ sort's
sort_key = &87
sort_id = &88

ORG &A000

.entry
    JMP init                \ +0
    JMP update              \ +3
    JMP colours             \ +6
    JMP forget              \ +9
    JMP checksum            \ +12
    JMP targets             \ +15
    JMP field               \ +18
    JMP status              \ +21
    JMP set_rate            \ +24
    EQUW line_lo, line_hi, frame_lo, frame_hi       \ +27
    EQUB SPRITES, FRAMES                            \ +35

\ init: the timer, the save buffers' addresses, colours, and forget.
.init
    LDA USER_VIA_ACR        \ ACR bit 5 clear: timer 2 counts clock cycles, one-shot
    AND #&DF
    STA USER_VIA_ACR
    LDA #&20                \ no interrupts from timer 2: only its count is read
    STA USER_VIA_IER
    LDA #LO(SAVE_BUFFERS)
    STA p
    LDA #HI(SAVE_BUFFERS)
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
    LDA #0
    STA placed, X
    STA shown, X
    STA steps, X
    STA late, X
    INX
    CPX #SPRITES
    BNE init_loop
    LDA #0
    LDX #status_end - status_start - 1
.init_status
    STA status_start, X
    DEX
    BPL init_status
    LDA #4 * 16             \ until ticks are seen: 4 fields
    STA prediction
    LDA #2
    JSR rate_a
    \ and forget

.forget
    PHP
    SEI
    LDA #0
    LDX #SPRITES - 1
.forget_loop
    STA drawn, X
    DEX
    BPL forget_loop
    PLP
    RTS

.colours
    LDY #5
    LDA (block), Y
    TAX
    INY
    PHP
    SEI
    LDA (block), Y          \ ink
    INY
    EOR (block), Y          \ EOR contrast
    STA sprite_xor, X
    LDA (block), Y
    STA sprite_contrast, X
    PLP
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
    LDA #1                  \ field keeps out meanwhile
    STA busy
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
    LDA #0
    STA busy
    RTS

\ targets: see the top.
.targets
    LDY #5
    LDA (block), Y
    STA flags
    AND #&3F
    STA count
    BIT flags
    BPL targets_entries
    JSR measure_tick
.targets_entries
    LDA #6
    STA entry_y
.targets_next
    LDA count
    BNE targets_one
    RTS
.targets_one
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
    STA new_frame           \ the picture
    INY
    LDA (block), Y
    STA den
    INY
    STY entry_y
    LDX sprite
    BIT new_flags
    BVC targets_show
    PHP                     \ hide it
    SEI
    LDA #0
    STA shown, X
    STA steps, X
    PLP
    JMP targets_next
.targets_show
    LDA new_x               \ target_x = x * 16, with bit 8 of x
    ASL A
    ASL A
    ASL A
    ASL A
    STA target_x
    LDA new_x
    LSR A
    LSR A
    LSR A
    LSR A
    BIT new_flags
    BPL targets_x_high
    ORA #&10
.targets_x_high
    STA target_x + 1
    LDA new_y               \ target_y = y * 16
    ASL A
    ASL A
    ASL A
    ASL A
    STA target_y
    LDA new_y
    LSR A
    LSR A
    LSR A
    LSR A
    STA target_y + 1
    LDA den
    BNE targets_fields
    LDA prediction          \ 0 fields: (prediction + 8) / 16, at least 1
    CLC
    ADC #8
    STA num
    LDA prediction + 1
    ADC #0
    ASL A
    ASL A
    ASL A
    ASL A
    STA num + 1
    LDA num
    LSR A
    LSR A
    LSR A
    LSR A
    ORA num + 1
    BNE targets_predicted
    LDA #1
.targets_predicted
    STA den
.targets_fields
    LDA placed, X
    BEQ targets_jump
    LDA new_flags
    AND #&20
    BNE targets_jump
    PHP                     \ the step: (target - where it is) / fields
    SEI
    SEC
    LDA target_x
    SBC x16_lo, X
    STA num
    LDA target_x + 1
    SBC x16_hi, X
    STA num + 1
    PLP
    JSR signed_divide
    LDA num
    STA step_x_lo
    LDA num + 1
    STA step_x_hi
    LDX sprite
    PHP
    SEI
    SEC
    LDA target_y
    SBC y16_lo, X
    STA num
    LDA target_y + 1
    SBC y16_hi, X
    STA num + 1
    PLP
    JSR signed_divide
    LDX sprite
    PHP
    SEI
    LDA step_x_lo
    STA dx_lo, X
    LDA step_x_hi
    STA dx_hi, X
    LDA num
    STA dy_lo, X
    LDA num + 1
    STA dy_hi, X
    JSR targets_set
    LDA den
    STA steps, X
    PLP
    JMP targets_next
.targets_jump
    PHP
    SEI
    LDA target_x
    STA x16_lo, X
    LDA target_x + 1
    STA x16_hi, X
    LDA target_y
    STA y16_lo, X
    LDA target_y + 1
    STA y16_hi, X
    JSR targets_set
    LDA #0
    STA steps, X
    PLP
    JMP targets_next

\ targets_set: sprite X's target, picture, and shown
.targets_set
    LDA target_x
    STA tx_lo, X
    LDA target_x + 1
    STA tx_hi, X
    LDA target_y
    STA ty_lo, X
    LDA target_y + 1
    STA ty_hi, X
    LDA new_frame
    STA picture, X
    LDA #1
    STA shown, X
    STA placed, X
    RTS

\ measure_tick: the fields since the last tick, into last_interval and the prediction.
.measure_tick
    PHP
    SEI
    LDA fields
    STA target_x
    LDA fields + 1
    STA target_x + 1
    PLP
    SEC
    LDA target_x
    SBC last_tick
    STA num
    LDA target_x + 1
    SBC last_tick + 1
    BEQ measure_short
    LDA #255
    STA num
.measure_short
    LDA target_x
    STA last_tick
    LDA target_x + 1
    STA last_tick + 1
    LDA ticks_seen
    BNE measure_update
    INC ticks_seen          \ the first tick: nothing to measure from
    RTS
.measure_update
    LDA num
    STA last_interval
    LDA #0                  \ target_y = the interval * 16
    STA target_y + 1
    LDA num
    ASL A
    ROL target_y + 1
    ASL A
    ROL target_y + 1
    ASL A
    ROL target_y + 1
    ASL A
    ROL target_y + 1
    STA target_y
    SEC                     \ prediction += (target_y - prediction) / 4
    LDA target_y
    SBC prediction
    STA num
    LDA target_y + 1
    SBC prediction + 1
    STA num + 1
    CMP #&80
    ROR num + 1
    ROR num
    LDA num + 1
    CMP #&80
    ROR num + 1
    ROR num
    CLC
    LDA prediction
    ADC num
    STA prediction
    LDA prediction + 1
    ADC num + 1
    STA prediction + 1
    RTS

\ signed_divide: num = num / den, num signed, den 1 to 255, rounded towards zero. Y corrupted.
.signed_divide
    LDA num + 1
    STA sign
    BPL signed_divide_positive
    JSR negate
.signed_divide_positive
    LDA #0
    STA rem
    LDY #16
.divide_loop
    ASL num
    ROL num + 1
    ROL rem
    BCS divide_subtract     \ rem passed 255: it is certainly at least den
    LDA rem
    CMP den
    BCC divide_next
.divide_subtract
    LDA rem
    SBC den                 \ carry is set on both ways here
    STA rem
    INC num
.divide_next
    DEY
    BNE divide_loop
    LDA sign
    BPL divide_done
.negate
    SEC
    LDA #0
    SBC num
    STA num
    LDA #0
    SBC num + 1
    STA num + 1
.divide_done
    RTS

\ set_rate: see the top.
.set_rate
    LDY #5
    LDA (block), Y
.rate_a
    PHP
    SEI
    STA rate
    TAX
    LDA #0                  \ budget = rate * 78 - BUDGET_MARGIN
.rate_budget
    CLC
    ADC #BEAM_FIELD_UNITS
    DEX
    BNE rate_budget
    SEC
    SBC #BUDGET_MARGIN
    STA budget
    PLP
    RTS

.status
    PHP
    SEI
    LDY #5
    LDX #0
.status_loop
    LDA status_start, X
    STA (block), Y
    INY
    INX
    CPX #status_end - status_start
    BNE status_loop
    PLP
    RTS

\ field: see the top. Called with interrupts off, in the vertical sync interrupt, just after sync.
.field
    INC fields
    BNE field_counted
    INC fields + 1
.field_counted
    INC owed                \ a step for each field, drawn or not
    INC since_frame
    LDA since_frame
    CMP rate
    BCS field_due
    RTS
.field_due
    LDA in_field
    BEQ field_free
    INC overruns            \ the last frame is still drawing: this one waits for the next field
    RTS
.field_free
    LDA busy
    BEQ field_run
    INC skipped
    RTS
.field_run
    LDA #0
    STA since_frame
    INC in_field
    JSR start_beam_timer
    LDA #&02                \ vertical sync's flag in the system VIA, cleared, so that interrupts can come in
    STA SYSTEM_VIA_IFR
    LDA MOS_A_COPY
    PHA
    LDX #&78                \ the zero page used here
.field_save
    LDA 0, X
    PHA
    INX
    CPX #&8B
    BNE field_save
    PHP
    SEI
    LDA owed
    STA to_step
    LDA #0
    STA owed
    PLP
    CLI
    JSR step_and_collect
    JSR sort
    JSR draw_list
    SEI
    LDA #&FF                \ how long it took
    SEC
    SBC USER_VIA_T2_HIGH
    STA field_time
    CMP field_longest
    BCC field_timed
    STA field_longest
.field_timed
    LDX #&8A
.field_restore
    PLA
    STA 0, X
    DEX
    CPX #&77
    BNE field_restore
    PLA
    STA MOS_A_COPY
    DEC in_field
    RTS

\ step_and_collect: move each sprite a step, and list those to redraw, with the lowest line each reaches.
.step_and_collect
    LDA #0
    STA count
    LDX #SPRITES - 1
.collect_loop
    LDA placed, X
    BNE collect_placed
    JMP collect_next
.collect_placed
    LDA to_step
    STA top                 \ the steps to take: one, or more after missed fields
.collect_step
    LDA steps, X
    BEQ collect_still
    CLC
    LDA x16_lo, X
    ADC dx_lo, X
    STA x16_lo, X
    LDA x16_hi, X
    ADC dx_hi, X
    STA x16_hi, X
    CLC
    LDA y16_lo, X
    ADC dy_lo, X
    STA y16_lo, X
    LDA y16_hi, X
    ADC dy_hi, X
    STA y16_hi, X
    DEC steps, X
    BNE collect_stepped
    LDA tx_lo, X            \ there: exactly
    STA x16_lo, X
    LDA tx_hi, X
    STA x16_hi, X
    LDA ty_lo, X
    STA y16_lo, X
    LDA ty_hi, X
    STA y16_hi, X
    JMP collect_still
.collect_stepped
    DEC top
    BNE collect_step
.collect_still
    LDA shown, X
    BNE collect_shown
    LDA drawn, X
    BNE collect_hide
    JMP collect_next
.collect_hide
    LDA #&40
    STA next_flags, X
    LDA sprite_y, X
    STA next_y, X
    JMP collect_add
.collect_shown
    LDA y16_lo, X           \ y = y16 / 16
    LSR A
    LSR A
    LSR A
    LSR A
    STA tmp
    LDA y16_hi, X
    ASL A
    ASL A
    ASL A
    ASL A
    ORA tmp
    STA next_y, X
    LDA x16_lo, X           \ x = x16 / 16: its low 8 bits, and bit 8 as bit 7 of the flags
    LSR A
    LSR A
    LSR A
    LSR A
    STA tmp
    LDA x16_hi, X
    ASL A
    ASL A
    ASL A
    ASL A
    ORA tmp
    STA next_x, X
    LDA x16_hi, X
    AND #&10
    ASL A
    ASL A
    ASL A
    STA next_flags, X
    LDA picture, X          \ the frame: 4 * picture + x's shift
    ASL A
    ASL A
    STA tmp
    LDA next_x, X
    AND #3
    ORA tmp
    STA next_frame, X
    LDA drawn, X            \ drawn just so already?
    BEQ collect_add
    LDA next_frame, X
    CMP sprite_frame, X
    BNE collect_add
    LDA next_y, X
    CMP sprite_y, X
    BNE collect_add
    LDA next_x, X           \ col8 = (x AND &1FC) * 2
    AND #&FC
    ASL A
    CMP sprite_col8_lo, X
    BNE collect_add
    LDA #0
    ROL A
    STA tmp
    LDA next_flags, X
    ASL A
    LDA #0
    ROL A
    ASL A
    ORA tmp
    CMP sprite_col8_hi, X
    BEQ collect_next
.collect_add
    LDA late, X             \ left over last field: first this time
    BEQ collect_on_time
    LDA #0
    BEQ collect_key
.collect_on_time
    LDA next_y, X           \ the key: the lower of where it goes and where it is drawn
    LDY drawn, X
    BEQ collect_key
    CMP sprite_y, X
    BCS collect_key
    LDA sprite_y, X
.collect_key
    LDY count
    STA list_key, Y
    TXA
    STA list_id, Y
    INC count
.collect_next
    DEX
    BMI collect_done
    JMP collect_loop
.collect_done
    RTS

\ sort: the list, by key, lowest first (an insertion sort: the list is short).
.sort
    LDX #1
.sort_outer
    CPX count
    BCS sort_done
    LDA list_key, X
    STA sort_key
    LDA list_id, X
    STA sort_id
    TXA
    TAY
.sort_inner
    CPY #0
    BEQ sort_place
    LDA list_key - 1, Y
    CMP sort_key
    BCC sort_place
    BEQ sort_place
    STA list_key, Y
    LDA list_id - 1, Y
    STA list_id, Y
    DEY
    JMP sort_inner
.sort_place
    LDA sort_key
    STA list_key, Y
    LDA sort_id
    STA list_id, Y
    INX
    JMP sort_outer
.sort_done
    RTS

\ draw_list: redraw the listed sprites, each when the beam is out of its way: each time the first in the list that
\ can be drawn now, so that while the beam passes some, others are drawn. Drawn ones are marked with bit 7.
.draw_list
    LDA count
    STA flags               \ how many are left
.draw_list_scan
    LDA flags
    BNE draw_list_pass
    RTS
.draw_list_pass
    LDA #&FF                \ out of time? leave the rest for the next field, marked late
    SEC
    SBC USER_VIA_T2_HIGH
    CMP budget
    BCS draw_list_out_of_time
    LDX #0
.draw_list_try
    CPX count
    BCS draw_list_scan      \ none can go yet: look again
    LDA list_id, X
    BMI draw_list_skip
    STX entry_y
    TAX
    STX sprite
    LDA next_flags, X
    STA new_flags
    LDA next_x, X
    STA new_x
    LDA next_y, X
    STA new_y
    LDA next_frame, X
    STA new_frame
    JSR region
    JSR beam_clear
    BCC draw_list_later
    LDX sprite
    LDA drawn, X
    BEQ draw_list_draw
    JSR restore
.draw_list_draw
    BIT new_flags
    BVS draw_list_drawn
    JSR save_and_draw
.draw_list_drawn
    LDX sprite
    LDA #0
    STA late, X
    LDX entry_y
    LDA list_id, X
    ORA #&80
    STA list_id, X
    DEC flags
    JMP draw_list_scan
.draw_list_later
    LDX entry_y
.draw_list_skip
    INX
    JMP draw_list_try
.draw_list_out_of_time
    LDY #0
.draw_list_late
    LDA list_id, Y
    BMI draw_list_late_next
    TAX
    LDA #1
    STA late, X
    INC deferred
.draw_list_late_next
    INY
    CPY count
    BNE draw_list_late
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

\ beam_clear: carry set if the beam is outside top to bottom, and won't reach top within BEAM_REDRAW_UNITS.
.beam_clear
    JSR beam_unit
    STA beam
    CMP top
    BCC beam_clear_outside
    LDA bottom
    CMP beam
    BCS beam_clear_no       \ inside
.beam_clear_outside
    LDA top
    SEC
    SBC beam
    BCS beam_clear_distance
    ADC #BEAM_FIELD_UNITS
.beam_clear_distance
    CMP #BEAM_REDRAW_UNITS + 1
    RTS
.beam_clear_no
    CLC
    RTS

\ wait_for_beam: until beam_clear.
.wait_for_beam
    JSR beam_clear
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
\ Moving on its own
.placed             SKIP SPRITES    \ given a target yet
.shown              SKIP SPRITES
.picture            SKIP SPRITES
.steps              SKIP SPRITES    \ fields left to the target
.x16_lo             SKIP SPRITES    \ where it is, in sixteenths of a pixel
.x16_hi             SKIP SPRITES
.y16_lo             SKIP SPRITES
.y16_hi             SKIP SPRITES
.dx_lo              SKIP SPRITES    \ its step each field
.dx_hi              SKIP SPRITES
.dy_lo              SKIP SPRITES
.dy_hi              SKIP SPRITES
.tx_lo              SKIP SPRITES    \ its target
.tx_hi              SKIP SPRITES
.ty_lo              SKIP SPRITES
.ty_hi              SKIP SPRITES
.next_flags         SKIP SPRITES    \ what field will draw
.next_x             SKIP SPRITES
.next_y             SKIP SPRITES
.next_frame         SKIP SPRITES
.list_id            SKIP SPRITES
.list_key           SKIP SPRITES
.late               SKIP SPRITES    \ left over by the last field
.in_field           SKIP 1
.rate               SKIP 1          \ fields a frame
.budget             SKIP 1          \ units into a frame after which no redraw starts
.since_frame        SKIP 1          \ fields since the last frame
.owed               SKIP 1          \ fields since field last stepped
.to_step            SKIP 1
.busy               SKIP 1
.ticks_seen         SKIP 1
.last_tick          SKIP 2
.status_start                       \ in the order status sends them
.fields             SKIP 2
.skipped            SKIP 1
.overruns           SKIP 1
.prediction         SKIP 2
.last_interval      SKIP 1
.field_time         SKIP 1          \ how long the last field's work took, in 256-microsecond units
.field_longest      SKIP 1          \ and the longest
.deferred           SKIP 1          \ redraws left to the next field, for want of time
.status_end
ALIGN &100
.line_lo            SKIP 256
.line_hi            SKIP 256
.end

ASSERT end <= &B000

SAVE "sprites.bin", entry, code_end
