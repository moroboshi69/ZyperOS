; SPDX-License-Identifier: GPL-3.0-only
; Fetch: what has to be fast. The blank's work, and sprites from a list.
.include "hdr.asm"

; Low RAM: seen in bank 0 and in $7e, so by the game's C and by these routines
.DEFINE FX_COUNT 18              ; main.c's FX

.RAMSECTION ".fetch_low" BANK 0 SLOT 1 PRIORITY -10
nmi_ready     dsb 2          ; the frame is whole: the blank may show it
nmi_len       dsb 2          ; bytes used in nmi_queue
nmi_queue     dsb 320        ; VRAM word address, source, its bank | VMAIN << 8, bytes
nmi_palette   dsb 2          ; offset into palettes, $ffff for none
nmi_sky       dsb 2          ; the sky's HDMA table
nmi_bright    dsb 2
nmi_cam       dsb 2          ; BG1 under the toys' row
nmi_back      dsb 2          ; BG2
nmi_drift     dsb 8          ; BG3's four rows of clouds
hd_cam        dsb 8
hd_drift      dsb 14
ms_x          dsb 2          ; a sprite's middle on the screen
ms_y          dsb 2
ms_p          dsb 2          ; its place in metas
ms_attr       dsb 2          ; added to each cell's attributes: priority, palette
ms_o          dsb 2          ; bytes of OAM used
ms_n          dsb 2
ms_row        dsb 2
ms_last       dsb 2          ; what the frame before used
busy_now      dsb 2          ; lines from the blank's start to ms_end
oam_hi        dsb 512        ; a sprite's size and ninth x bit, at its OAM offset
.ENDS

.BASE $80
.SECTION ".fetch_nmi" SUPERFREE

.accu 16
.index 16
.16bit

; The library's interrupt calls this first thing in the blank, after OAM
fetch_nmi:
	phb
	pea $8080
	plb
	plb
	jsl fetch_music            ; its time comes, the picture whole or not
	lda.w nmi_ready
	bne +
	plb
	rtl
+	stz.w nmi_ready
	lda.w #$1801               ; both bytes of a VRAM word
	sta.w $4300
	ldx.w #0
@next:
	cpx.w nmi_len
	bcs @sent
	lda.w nmi_queue,x
	sta.w $2116
	lda.w nmi_queue+2,x
	sta.w $4302
	lda.w nmi_queue+6,x
	sta.w $4305
	sep #$20
	lda.w nmi_queue+4,x
	sta.w $4304
	lda.w nmi_queue+5,x
	sta.w $2115
	lda.b #1
	sta.w $420b
	rep #$20
	txa
	clc
	adc.w #8
	tax
	bra @next
@sent:
	stz.w nmi_len
	lda.w nmi_palette
	bmi +
	clc
	adc.w #palettes
	sta.w $4302
	lda.w #512
	sta.w $4305
	lda.w #$2200
	sta.w $4300
	lda.w #$ffff
	sta.w nmi_palette
	sep #$20
	lda.b #:palettes
	sta.w $4304
	stz.w $2121
	lda.b #1
	sta.w $420b
	rep #$20
+
	; the lines' tables: the sky's color, the toys' row held still, the clouds
	lda.w nmi_sky
	sta.w $4312
	lda.w nmi_cam
	sta.w hd_cam+4
	lda.w nmi_drift
	sta.w hd_drift+1
	lda.w nmi_drift+2
	sta.w hd_drift+4
	lda.w nmi_drift+4
	sta.w hd_drift+7
	lda.w nmi_drift+6
	sta.w hd_drift+10
	sep #$20
	lda.w nmi_back
	sta.w $210f
	lda.w nmi_back+1
	sta.w $210f
	lda.b #$1e
	sta.w $420c
	lda.w nmi_bright
	sta.w $2100
	rep #$20
	plb
	rtl
.ENDS

.SECTION ".fetch_lines" SUPERFREE
.accu 16
.index 16
.16bit

; void lines_init(void): HDMA channels 1 to 3
lines_init:
	php
	phb
	rep #$30
	pea $8080
	plb
	plb
	lda.w #$2103               ; the color's number and the color
	sta.w $4310
	lda.w #skies
	sta.w $4312
	sta.w nmi_sky
	lda.w #$0d02               ; BG1's and BG3's H scroll, written twice
	sta.w $4320
	lda.w #$1102
	sta.w $4330
	lda.w #hd_cam
	sta.w $4322
	lda.w #hd_drift
	sta.w $4332
	sep #$20
	lda.b #:skies
	sta.w $4314
	stz.w $4324
	stz.w $4334
	lda.b #24
	sta.w hd_cam
	stz.w hd_cam+1
	stz.w hd_cam+2
	lda.b #1
	sta.w hd_cam+3
	stz.w hd_cam+6
	lda.b #39
	sta.w hd_drift
	lda.b #18
	sta.w hd_drift+3
	lda.b #11
	sta.w hd_drift+6
	lda.b #1
	sta.w hd_drift+9
	stz.w hd_drift+12
	rep #$20
	lda.w #$ffff
	sta.w nmi_palette
	plb
	plp
	rtl

; void draw(u16 what, s16 x, s16 y, u16 attr): a metasprite, its middle at x, y in the meadow
draw:
	lda 6,s
	sec
	sbc.w cam
	sta.l ms_x
	lda 4,s
	sta.l ms_p
	lda 8,s
	sta.l ms_y
	lda 10,s
	sta.l ms_attr
	; and on into

; void ms_draw(void): the metasprite at ms_p, its middle at ms_x, ms_y on the screen
ms_draw:
	phb
	phd
	pea (:metas | $80) << 8 | (:metas | $80)
	plb
	plb
	lda.w #ms_x
	tcd
	ldy.w ms_p
	ldx.w ms_o
	lda.w metas,y
	sta.w ms_n
	iny
	iny
@cell:
	cpx.w #512
	bcs @end
	lda.w metas+2,y
	clc
	adc.b ms_y-ms_x
	cmp.w #224
	bcs @high
@row:
	and.w #$ff
	xba
	sta.b ms_row-ms_x
	lda.w metas,y
	clc
	adc.b 0
	cmp.w #256
	bcs @side
	ora.b ms_row-ms_x
	sta.l oamMemory,x
	lda.w metas+6,y
@rest:
	sta.w oam_hi,x
	lda.w metas+4,y
	clc
	adc.b ms_attr-ms_x
	sta.l oamMemory+2,x
	inx
	inx
	inx
	inx
@skip:
	tya
	clc
	adc.w #8
	tay
	dec.b ms_n-ms_x
	bne @cell
@end:
	stx.w ms_o
	pld
	plb
	rtl
@high:                          ; over the top edge, with its foot in the picture
	cmp.w #$fff1
	bcs @row
	bra @skip
@side:                          ; the same at the left edge: the ninth bit of x
	cmp.w #$fff1
	bcc @skip
	and.w #$ff
	ora.b ms_row-ms_x
	sta.l oamMemory,x
	lda.w metas+6,y
	ora.w #1
	bra @rest

; void fx_move(void): every effect's place and time, one step on
fx_move:
	ldx.w #(FX_COUNT - 1) * 2
-	lda.w fx_kind,x
	beq +
	inc.w fx_t,x
	lda.w fx_x,x
	clc
	adc.w fx_vx,x
	sta.w fx_x,x
	lda.w fx_y,x
	clc
	adc.w fx_vy,x
	sta.w fx_y,x
+	dex
	dex
	bpl -
	rtl

; void ms_end(void): the rest of OAM put away, the high bits packed
ms_end:
	php
	phb
	rep #$30
	pea $7e7e
	plb
	plb
	ldx.w ms_o
	lda.w #$f000
@away:                          ; only what the last frame used
	cpx.w ms_last
	bcs +
	sta.w oamMemory,x
	stz.w oam_hi,x
	inx
	inx
	inx
	inx
	bra @away
+	lda.w ms_o
	sta.w ms_last
	sep #$20
	ldx.w #0
	ldy.w #0
@pack:
	lda.w oam_hi+12,x
	asl a
	asl a
	ora.w oam_hi+8,x
	asl a
	asl a
	ora.w oam_hi+4,x
	asl a
	asl a
	ora.w oam_hi,x
	sta.w oamMemory+512,y
	iny
	rep #$20
	txa
	clc
	adc.w #16
	tax
	sep #$20
	cpx.w #512
	bcc @pack
	; how far down the picture is: the line counter, less the blank's first line
	lda.l $80213f
	lda.l $802137
	lda.l $80213d
	xba
	lda.l $80213d
	and.b #1
	xba
	rep #$20
	sec
	sbc.w #225
	bcs +
	adc.w #262
+	sta.w busy_now
	stz.w ms_o
	plb
	plp
	rtl
.ENDS
