@ SPDX-License-Identifier: GPL-3.0-only
@ Original NDS radio test. An ARM9 idle loop leaves the ARM7 in charge.
@ A selects the wireless parent. It associates a client and sends one
@ multiplayer command per frame. The other DS responds through its radio.
@ RAM at 0x02100004 counts successful slots or CMDs, +8 failures or ACKs.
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
    ldrh r7, [r4]
    tst r7, #1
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
    mov r7, #0
    mov r8, #0
    mov r9, #0
    @ Radio receiver is ready first; issue association once.
    mov lr,pc; b next_frame
    mov lr,pc; b next_frame
    mov lr,pc; b next_frame
    mov r1, #0x8800
    strh r1, [r0,#0xa0]
    mov lr,pc; b next_frame
    mov lr,pc; b next_frame
    @ CMD to 03:09:bf:00:00:00; 512 us reply; client mask 2.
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
cmd:
    mov r1, #0
    strh r1, [r3,#0]
    strh r1, [r3,#4]
    mov r1, #1
    strh r1, [r0,#0xee]       @ W_CMDCOUNTCNT
    ldr r1, =1500
    strh r1, [r2,#0x18]       @ W_CMDCOUNT 15000 us
    mov r1, #0x8800
    strh r1, [r0,#0x90]       @ W_TXSLOTCMD
    mov lr,pc; b next_frame
    ldrh r1, [r3,#0]
    str r1, [r5]
    cmp r1, #1
    addeq r7, r7, #1
    addne r8, r8, #1
    str r7, [r5,#4]
    str r8, [r5,#8]
    b cmd
client:
    ldr r1, =0x0581
    strh r1, [r0,#0xd0]       @ also accept multiplayer ACKs
    mov r1, #1
    strh r1, [r0,#0x28]
    mov r7, #0
    mov r8, #0
    mov r9, #0
    mov r10,#0
    @ Receiver listens and lets radio issue default replies.
rx:
    ldrh r1, [r0,#0x10]
    tst r1, #1
    beq rx
    ldrh r1, [r6]
    str r1, [r5]
    and r1, r1, #15
    cmp r1,#12
    addeq r7,r7,#1
    cmp r1,#13
    addeq r8,r8,#1
    add r9,r9,#1
    str r7, [r5,#4]
    str r8, [r5,#8]
    str r9, [r5,#12]
    mov r1, #1
    strh r1, [r0,#0x10]
    orr r1, r1, #0x8000
    strh r1, [r0,#0x30]
    b rx
next_frame:
    ldr r11, =0x04000006
1:  ldrh r1, [r11]
    cmp r1, #192
    bhs 1b
2:  ldrh r1, [r11]
    cmp r1, #192
    blo 2b
    bx lr
    .ltorg
