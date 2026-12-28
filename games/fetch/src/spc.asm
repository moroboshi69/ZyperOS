; SPDX-License-Identifier: GPL-3.0-only
; Fetch: the sound chip's program. The music is too long for its 64 KB, so it
; comes from the ROM a frame at a time and is played while it comes: on each
; line of the picture HDMA leaves four bytes in the ports (src/engine.asm,
; fetch_music), a number and three bytes of BRR. Six lines are a pair, a block
; of 16 samples for the left and one for the right.
;
;   line 0       $80 | the frame, pairs that come, the music's volume, -
;   line 1       7, an effect | its side << 5 (0 for none), its note, -
;   then a pair  1 to 3: the left block; 4 to 6: the right block
;
; A line is 65 of this chip's cycles. The longest way from one to the next is 68
; here, once in 28 pairs, and most are under 50, so none is missed; should one
; be, the next frame puts things right.
.MEMORYMAP
	SLOTSIZE $500
	DEFAULTSLOT 0
	SLOT 0 $0200
.ENDME
.ROMBANKSIZE $500
.ROMBANKS 1

.DEFINE HALF 252                 ; 28 blocks, what an 8-bit offset reaches
.DEFINE RING_L $0700             ; two halves each
.DEFINE RING_R $0900
.DEFINE LEVEL_START 28

.ENUM $00
half      db                     ; the half of the rings that is being filled
slot      db                     ; the block in it
endf      db                     ; 3, BRR's end and loop, while the ring's last block comes
frame     db
pairs     db                     ; that come
left      db                     ; of them
level     db                     ; blocks written and not played
playing   db
volume    db
effect    db
note      db
voice     db                     ; of the last effect: 2 to 7
bits      db
tmp       db
.ENDE

.BANK 0 SLOT 0
.ORG 0
.SECTION "spc" FORCE
start:
	clrp
	mov x, #$cf
	mov sp, x
	mov x, #0
-	mov a, !dsp_first+x
	bmi +
	mov $f2, a
	mov a, !dsp_first+1+x
	mov $f3, a
	inc x
	inc x
	bra -
+	mov a, #0
	mov y, #0
-	mov !RING_L+y, a
	mov !RING_L+$100+y, a
	mov !RING_R+y, a
	mov !RING_R+$100+y, a
	inc y
	bne -
	mov a, #3
	mov !RING_L+504-9, a
	mov !RING_R+504-9, a
	mov frame, #0
	mov effect, #0
	mov voice, #2
	mov $fa, #16                  ; timer 0: 2 ms, in which 3 blocks are played
	mov $f1, #$01
	call !silence

; A line of the picture: 42 cycles once it is there
.MACRO LINE ARGS N, TO, OUT, FLAG
-	mov a, $f4
	bmi OUT
	cmp a, #N
	bne -
	mov a, $f5
.IF FLAG == 1
	or a, endf
.ENDIF
	mov !TO+y, a
	inc y
	mov a, $f6
	mov !TO+y, a
	inc y
	mov a, $f7
	mov !TO+y, a
	inc y
.ENDM

; ---- a frame ----
wait:
	mov a, $f4
	bpl wait
	mov a, $f4                    ; a port read while it is written can be neither value
header:
	cmp a, frame
	beq wait
	mov frame, a
	mov a, $f5
	mov pairs, a
	mov left, a
	mov a, $f6
	mov volume, a
-	mov a, $f4
	cmp a, #7
	bne -
	mov a, $f5
	mov effect, a
	mov a, $f6
	mov note, a
	mov a, left
	beq out0
	mov y, slot
	mov a, half
	beq pair0
	jmp !pair1

; The loop once for each half of the rings: from one to the other there is no
; time to work out an address
pair0:
	LINE 1, RING_L, out0, 0
	LINE 2, RING_L, out0, 0
	LINE 3, RING_L, out0, 0
	mov y, slot
	bra +
out0:
	jmp !done
+	LINE 4, RING_R, out0, 0
	LINE 5, RING_R, out0, 0
	LINE 6, RING_R, out0, 0
	cmp y, #HALF
	beq +
	mov slot, y
	dec left
	beq out0
	jmp !pair0
+	mov y, #0
	mov slot, y
	mov half, #1
	dec left
	beq out0

pair1:
	LINE 1, RING_L + HALF, out1, 1
	LINE 2, RING_L + HALF, out1, 0
	LINE 3, RING_L + HALF, out1, 0
	mov y, slot
	bra +
out1:
	jmp !done
+	LINE 4, RING_R + HALF, out1, 1
	LINE 5, RING_R + HALF, out1, 0
	mov a, #0                     ; the last block of the ring is next: it says so
	cmp y, #HALF - 9 - 3
	bne +
	mov a, #3
+	mov endf, a
	LINE 6, RING_R + HALF, out1, 0
	cmp y, #HALF
	beq +
	mov slot, y
	dec left
	beq out1
	jmp !pair1
+	mov y, #0
	mov slot, y
	mov half, y
	dec left
	beq out1
	jmp !pair0

done:
	; how much there is: what came, less what was played
	mov a, pairs
	setc
	sbc a, left
	clrc
	adc a, level
	mov level, a
	mov a, playing
	beq @still
	mov a, $fd
	mov tmp, a
	asl a
	clrc
	adc a, tmp
	mov tmp, a
	mov a, level
	setc
	sbc a, tmp
	mov level, a
	beq @lost
	cmp a, #56
	bcc @told
@lost:
	call !silence                 ; out of step: from the start of the ring
	bra @told
@still:
	mov a, level
	cmp a, #LEVEL_START
	bcc @told
	mov $f2, #$5c
	mov $f3, #0
	mov $f2, #$4c
	mov $f3, #3
	mov a, $fd
	mov playing, #1
@told:
	mov a, level
	mov $f5, a
	mov $f2, #$00
	mov a, volume
	mov $f3, a
	mov $f2, #$11
	mov $f3, a
	mov a, effect
	beq +
	call !effect_play
+	jmp !wait

; the ring from its start, nothing in it
silence:
	mov $f2, #$5c
	mov $f3, #3
	mov a, #0
	mov playing, a
	mov level, a
	mov slot, a
	mov half, a
	mov endf, a
	ret

; an effect on the next of six voices
effect_play:
	mov a, voice
	inc a
	cmp a, #8
	bcc +
	mov a, #2
+	mov voice, a
	xcn a
	mov $f2, a                    ; its registers
	mov a, effect
	and a, #$1f
	mov x, a
	mov a, effect
	xcn a
	lsr a
	and a, #7
	mov y, a
	mov tmp, y
	mov a, !sides+y
	mov y, a
	mov a, !volumes+x
	mul ya
	mov $f3, y                    ; left
	inc $f2
	mov a, #7
	setc
	sbc a, tmp
	mov y, a
	mov a, !sides+y
	mov y, a
	mov a, !volumes+x
	mul ya
	mov $f3, y                    ; right
	inc $f2
	mov a, !lows+x
	clrc
	adc a, note
	mov y, a
	mov a, !pitch_lo+y
	mov $f3, a
	inc $f2
	mov a, !pitch_hi+y
	mov $f3, a
	inc $f2
	mov a, x
	inc a
	mov $f3, a                    ; its sample
	mov x, voice
	mov a, !voice_bits+x
	mov $f2, #$5c
	mov $f3, #0
	mov $f2, #$4c
	mov $f3, a
	ret

dsp_first:
	.db $6c, $e0                  ; quiet, no echo
	.db $5c, $ff, $4c, 0
	.db $0c, 127, $1c, 127, $2c, 0, $3c, 0, $4d, 0, $3d, 0, $2d, 0, $5d, $06
	; the music: 24000 samples a second, the left voice 0 and the right voice 1
	.db $00, 0, $01, 0, $02, 0, $03, $0c, $04, 0, $05, 0, $07, $7f
	.db $10, 0, $11, 0, $12, 0, $13, $0c, $14, 1, $15, 0, $17, $7f
	.db $25, 0, $27, $7f, $35, 0, $37, $7f, $45, 0, $47, $7f
	.db $55, 0, $57, $7f, $65, 0, $67, $7f, $75, 0, $77, $7f
	.db $5c, 0, $6c, $20, $ff
sides:
	.db 255, 245, 225, 200, 170, 135, 95, 60
voice_bits:
	.db 1, 2, 4, 8, 16, 32, 64, 128
; half tones up from 8000 samples a second
pitch_lo:
	.db <1024, <1085, <1149, <1218, <1290, <1367, <1448, <1534, <1625, <1722, <1825, <1933
	.db <2048, <2170, <2299, <2435, <2580, <2734, <2896, <3069, <3251, <3444, <3649, <3866
	.db <4096, <4340, <4598, <4871, <5161, <5468, <5793, <6137, <6502, <6889, <7298, <7732
	.db <8192
pitch_hi:
	.db >1024, >1085, >1149, >1218, >1290, >1367, >1448, >1534, >1625, >1722, >1825, >1933
	.db >2048, >2170, >2299, >2435, >2580, >2734, >2896, >3069, >3251, >3444, >3649, >3866
	.db >4096, >4340, >4598, >4871, >5161, >5468, >5793, >6137, >6502, >6889, >7298, >7732
	.db >8192
.include "gen/sounds.inc"
.ENDS

.ORG $400                         ; $0600, the samples' places
.SECTION "dir" FORCE
	.dw RING_L, RING_L, RING_R, RING_R
	.include "gen/dir.inc"
.ENDS
