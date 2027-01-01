; SPDX-License-Identifier: GPL-3.0-only
; Fetch: the console's side of the sound. src/spc.asm is the sound chip's, and
; says what goes over.
.include "hdr.asm"
.include "gen/music.inc"

.DEFINE MUSIC_BANK 20            ; the music's first bank; hdr.asm has 48

.RAMSECTION ".sound_low" BANK 0 SLOT 1 PRIORITY -10
snd_queue     dsb 16         ; effects that wait, a word each: id | side << 5 | note << 8
snd_in        dsb 2          ; bytes written to it, bytes sent
snd_out       dsb 2
mus_volume    dsb 2          ; 0 to 127
mus_again     dsb 2          ; from the start, please
mus_at        dsb 2          ; the next pair, in its bank
mus_bank      dsb 2
mus_level     dsb 2          ; pairs the sound chip has in hand
mus_low       dsb 2          ; the fewest since the start, and the most (test/play.c)
mus_high      dsb 2
mus_frame     dsb 2
mus_head      dsb 8          ; lines 0 and 1
mus_lines     dsb 12         ; the HDMA table
.ENDS

.BASE $80
.SECTION ".fetch_music" SUPERFREE
.accu 16
.index 16
.16bit

; First thing in each blank, data bank $80: the next frame's part of the music.
; The chip plays 24.96 pairs a frame by its own clock; it gets a pair more or
; less for every two it has under or over the middle.
fetch_music:
	lda.w mus_again
	beq +
	stz.w mus_again
	lda.w #$8000
	sta.w mus_at
	stz.w mus_bank
+	sep #$20
-	lda.w $2141                ; twice the same: not caught while it changes
	cmp.w $2141
	bne -
	sta.w mus_level
	rep #$20
	lda.w mus_frame
	cmp.w #120
	bcc @pairs
	lda.w mus_level
	cmp.w mus_low
	bcs +
	sta.w mus_low
+	cmp.w mus_high
	bcc @pairs
	sta.w mus_high
@pairs:
	lda.w #86                  ; 25 + (36 - level) / 2
	sec
	sbc.w mus_level
	bcs +
	lda.w #0
+	lsr a
	cmp.w #34
	bcc +
	lda.w #34
+	tax                        ; pairs
	inc.w mus_frame
	sep #$20
	lda.w mus_frame
	ora.b #$80
	sta.w mus_head
	txa
	sta.w mus_head+1
	lda.w mus_volume
	sta.w mus_head+2
	lda.b #7
	sta.w mus_head+4
	stz.w mus_head+5
	rep #$20
	lda.w snd_out
	cmp.w snd_in
	beq +
	and.w #14
	tay
	lda.w snd_queue,y
	sta.w mus_head+5
	inc.w snd_out
	inc.w snd_out
+	; the table: two lines of ours, then six a pair, 127 at the most in one entry
	sep #$20
	lda.b #$82
	sta.w mus_lines
	rep #$20
	lda.w #mus_head
	sta.w mus_lines+1
	stz.w mus_lines+3
	txa
	asl a
	sta.w mus_lines+10
	asl a
	clc
	adc.w mus_lines+10         ; pairs * 6: lines
	tay
	beq @table
	lda.w mus_at
	sta.w mus_lines+4
	cpy.w #128
	bcs +
	sep #$20
	tya
	ora.b #$80
	sta.w mus_lines+3
	stz.w mus_lines+6
	rep #$20
	bra @table
+	lda.w mus_at
	clc
	adc.w #127 * 4
	sta.w mus_lines+7
	tya
	sec
	sbc.w #127
	sep #$20
	ora.b #$80
	sta.w mus_lines+6
	lda.b #$ff
	sta.w mus_lines+3
	stz.w mus_lines+9
	rep #$20
@table:
	lda.w #mus_lines
	sta.w $4342
	sep #$20
	lda.w mus_bank
	clc
	adc.b #$80 + MUSIC_BANK
	sta.w $4347
	rep #$20
	; and on: a bank ends with the start of the next once more, so a frame's
	; part is never in two
	tya
	asl a
	asl a
	clc
	adc.w mus_at
	ldy.w mus_bank
	cpy.w #MUSIC_BANKS - 1
	bcs @last
	cmp.w #$8000 + MUSIC_STEP
	bcc @on
	sbc.w #MUSIC_STEP
	inc.w mus_bank
	bra @on
@last:
	cmp.w #$8000 + MUSIC_LAST
	bcc @on
	sbc.w #MUSIC_LAST
	stz.w mus_bank
@on:
	sta.w mus_at
	rtl
.ENDS

.SECTION ".sound_load" SUPERFREE
.accu 16
.index 16
.16bit

; A part to the sound chip through the program in its ROM: from X in the data
; bank, Y bytes, to snd_out there; mus_level is the number it waits for
part:
	sty.w mus_low
	lda.w snd_out
	sta.w $2142
	sep #$20
	lda.b #1
	sta.w $2141
	lda.w mus_level
	sta.w $2140
-	cmp.w $2140
	bne -
	ldy.w #0
@byte:
	lda.w $0000,x
	sta.w $2141
	tya
	sta.w $2140
-	cmp.w $2140
	bne -
	inx
	iny
	cpy.w mus_low
	bne @byte
	clc
	adc.b #2                   ; another number than the last, and not 0
	bne +
	lda.b #2
+	sta.w mus_level
	rep #$20
	rts

; void sound_load(void): the sound chip's program and the effects, and it runs
sound_load:
	php
	phb
	sep #$20
	lda.b #$80 | :spc_program
	pha
	plb
	rep #$30
	stz.w mus_at
	stz.w mus_bank
	stz.w mus_level
	stz.w mus_frame
	stz.w mus_high
	lda.w #$bbaa
-	cmp.w $2140
	bne -
	lda.w #$00cc
	sta.w mus_level
	lda.w #$0200
	sta.w snd_out
	ldx.w #spc_program
	ldy.w #spc_program_end - spc_program
	jsr part
	sep #$20
	lda.b #$80 | :spc_effects
	pha
	plb
	rep #$20
	lda.w #$0b00
	sta.w snd_out
	ldx.w #spc_effects
	ldy.w #spc_effects_end - spc_effects
	jsr part
	lda.w #$0200
	sta.w $2142
	sep #$20
	stz.w $2141
	lda.w mus_level
	sta.w $2140
-	cmp.w $2140
	bne -
	stz.w $2140
	lda.b #$44                 ; HDMA channel 4: four ports a line, from where the table says
	sta.w $4340
	lda.b #$40
	sta.w $4341
	stz.w $4344
	rep #$20
	stz.w snd_in
	stz.w snd_out
	stz.w mus_volume
	stz.w mus_level
	lda.w #255
	sta.w mus_low
	lda.w #1
	sta.w mus_again
	plb
	plp
	rtl
.ENDS

.SECTION ".spc_program" SUPERFREE
spc_program:
.incbin "gen/spc.bin"
spc_program_end:
.ENDS
.SECTION ".spc_effects" SUPERFREE
spc_effects:
.incbin "gen/effects.brr"
spc_effects_end:
.ENDS

.REPT MUSIC_BANKS INDEX I
.BANK MUSIC_BANK + I
.ORG 0
.SECTION "music{I}" FORCE KEEP
.incbin "gen/music.bin" SKIP I * $8000 READ $8000
.ENDS
.ENDR
