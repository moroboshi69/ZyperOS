@ SPDX-License-Identifier: GPL-3.0-only
@ Original NDS radio test, after association.s: a match as games hold it.
@ A selects the wireless parent, which sends `commands` multiplayer commands
@ in each frame. The client puts the reply to the next command into
@ W_TXBUF_REPLY1 before it can come, with a number that goes up by one.
@ The parent looks for a gap in those numbers, and the client for one in the
@ commands' own. RAM from 0x02100004:
@   parent: commands answered, not answered, answered with no data, gaps
@   client: commands, ACKs, frames of any kind, gaps
.syntax unified
.arm
.text
start:
    ldr r0, =0x04000304       @ POWCNT2
    mov r1, #3
    strh r1, [r0]
    ldr r0, =0x04800000
    mov r1, #0
    strh r1, [r0,#0x36]       @ W_POWER_US on
    ldr r1, =0x4001
    strh r1, [r0,#4]          @ initialize RX FIFO 0x4000..47ff
    mov r1, #0x8000
    strh r1, [r0,#0x40]       @ radio power
    add r2, r0, #0x100
    mov r1, #0
    strh r1, [r2,#0x7e]       @ generated type 3 RF, channel 1
    mov r1, #5
    strh r1, [r2,#0x7c]
    ldr r1, =0x8001
    strh r1, [r0,#0x30]       @ enable receive and reset write cursor
    mov r1, #3
    strh r1, [r0,#0xae]       @ enable LOC1 and CMD
    add r3, r0, #0x5000       @ TX header
    mov r1, #0x14
    strh r1, [r3,#8]
    mov r1, #32
    strh r1, [r3,#10]
    mov r1, #1
    strh r1, [r3,#40]
    ldr r4, =0x04000130
    mov r5, #0x02100000
    add r6, r0, #0x4000
    mov r7, #0
    mov r8, #0
    mov r9, #0
    mov r10, #0
    mov r12, #0
    @ A game brings its frames under the other console's by writing VCOUNT. The
    @ line after this 208 is then 202, or it counts as a gap.
    ldr r11, =0x04000006
1:  ldrh r1, [r11]
    cmp r1, #208
    bne 1b
    mov lr, #202
    strh lr, [r11]
1:  ldrh r1, [r11]
    cmp r1, #208
    beq 1b
    cmp r1, #202
    movne r1, #1
    strne r1, [r5,#16]
    @ A page gives its DS the first button only after the first frame.
    mov r11, #4
1:  mov lr,pc; b next_frame
    subs r11, r11, #1
    bne 1b
    ldrh r1, [r4]
    tst r1, #1
    bne client
    @ Host associates the other console on AID 1.
    mov r1, #0x8000
    strh r1, [r0,#0x80]
    mov r1, #0x10
    strh r1, [r3,#12]
    mvn r1, #0
    strh r1, [r3,#16]
    strh r1, [r3,#18]
    strh r1, [r3,#20]
    mov r1, #512
    strh r1, [r0,#0xc4]       @ W_CMDREPLYTIME
    @ The other console starts no more than half a second after this one.
    mov r8, #30
1:  mov lr,pc; b next_frame
    subs r8, r8, #1
    bne 1b
    mov r1, #0x8800
    strh r1, [r0,#0xa0]
    mov lr,pc; b next_frame
    mov lr,pc; b next_frame
    @ CMD to 03:09:bf:00:00:00; 512 us reply; client mask 2; its number.
    mov r1, #34
    strh r1, [r3,#10]
    mov r1, #0x28
    strh r1, [r3,#12]
    ldr r1, =0x0903
    strh r1, [r3,#16]
    mov r1, #0xbf
    strh r1, [r3,#18]
    mov r1, #0
    strh r1, [r3,#20]
    mov r1, #512
    strh r1, [r3,#36]
    mov r1, #2
    strh r1, [r3,#38]
frame:
    ldr r11, commands
cmd:
    ldr r1, =0x8001
    strh r1, [r0,#0x30]       @ the reply comes to 0x4000
    mov r1, #0
    strh r1, [r3,#0]
    strh r1, [r3,#4]
    strh r1, [r6,#12]
    add r12, r12, #1
    strh r12, [r3,#40]
    mov r1, #1
    strh r1, [r0,#0xee]       @ W_CMDCOUNTCNT
    ldr r1, =1500
    strh r1, [r2,#0x18]       @ W_CMDCOUNT 15000 us
    mov r1, #0x8800
    strh r1, [r0,#0x90]       @ W_TXSLOTCMD
1:  ldrh r1, [r3,#0]
    cmp r1, #0
    beq 1b
    str r1, [r5]
    cmp r1, #1
    addne r8, r8, #1
    bne 2f
    add r7, r7, #1
    ldr r1, =0x0118           @ data, as the client sends it below
    ldrh lr, [r6,#12]
    cmp lr, r1
    addne r9, r9, #1
    bne 2f
    ldrh r1, [r6,#36]         @ its number: the one after the last
    add r10, r10, #1
    cmp r1, r10
    ldrne lr, [r5,#16]
    addne lr, lr, #1
    strne lr, [r5,#16]
    mov r10, r1
2:  str r7, [r5,#4]
    str r8, [r5,#8]
    str r9, [r5,#12]
    subs r11, r11, #1
    bne cmd
    mov lr,pc; b next_frame
    b frame
commands:
    .word 1
client:
    ldr r1, =0x0581
    strh r1, [r0,#0xd0]       @ also accept multiplayer ACKs
    mov r1, #1
    strh r1, [r0,#0x28]
    mov r11, #0x880           @ one reply's place in halfwords, 0x900 the other
    mov lr,pc; b arm
rx:
    ldrh r1, [r0,#0x10]
    tst r1, #1
    beq rx
    ldrh r1, [r6]
    str r1, [r5]
    and r1, r1, #15
    add r9,r9,#1
    cmp r1,#13
    addeq r8,r8,#1
    cmp r1,#12
    bne 3f
    add r7,r7,#1
    ldrh r1, [r6,#40]         @ the command's number: the one after the last
    add r12, r12, #1
    cmp r1, r12
    ldrne lr, [r5,#16]
    addne lr, lr, #1
    strne lr, [r5,#16]
    mov r12, r1
    mov lr,pc; b arm         @ the next command's reply
3:  str r7, [r5,#4]
    str r8, [r5,#8]
    str r9, [r5,#12]
    mov r1, #1
    strh r1, [r0,#0x10]
    orr r1, r1, #0x8000
    strh r1, [r0,#0x30]
    b rx
arm:
    eor r11, r11, #0x180
    add r3, r6, r11, lsl #1
    mov r1, #0
    strh r1, [r3,#0]
    strh r1, [r3,#4]
    mov r1, #0x14
    strh r1, [r3,#8]
    mov r1, #32
    strh r1, [r3,#10]
    ldr r1, =0x0118
    strh r1, [r3,#12]
    ldr r1, =0x0903
    strh r1, [r3,#28]
    mov r1, #0xbf
    strh r1, [r3,#30]
    mov r1, #0x1000
    strh r1, [r3,#32]
    add r10, r10, #1
    strh r10, [r3,#36]
    orr r1, r11, #0x8000
    strh r1, [r0,#0x94]       @ W_TXBUF_REPLY1
    bx lr
next_frame:
    stmfd sp!, {r11}
    ldr r11, =0x04000006
1:  ldrh r1, [r11]
    cmp r1, #192
    bhs 1b
2:  ldrh r1, [r11]
    cmp r1, #192
    blo 2b
    ldmfd sp!, {r11}
    bx lr
    .ltorg
