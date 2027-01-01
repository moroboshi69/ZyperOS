@ SPDX-License-Identifier: GPL-3.0-only
@ Original NDS radio test. An ARM9 idle loop leaves the ARM7 in charge.
@ The ARM7 puts A/B in a local wireless frame. RAM at 0x02100000 holds
@ the last received value, receive count and local value (three u32s).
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
    mov r1, #1
    strh r1, [r0,#0xae]       @ enable LOC1
    add r3, r0, #0x5000       @ DS TX header, 2 Mbps, 32 bytes
    mov r1, #0x14
    strh r1, [r3,#8]
    mov r1, #32
    strh r1, [r3,#10]
    mov r1, #8
    strh r1, [r3,#12]         @ local data, BSSID 0
    mvn r1, #0
    strh r1, [r3,#16]
    strh r1, [r3,#18]
    strh r1, [r3,#20]         @ destination broadcast
    mov r1, #2
    strh r1, [r3,#22]         @ synthetic source address
    ldr r4, =0x04000130       @ KEYINPUT
    mov r5, #0x02100000
    add r6, r0, #0x4000       @ RX FIFO
    mov r7, #0
    mov r8, #0
again:
    ldrh r1, [r0,#0x10]       @ W_IF bit 0: received
    tst r1, #1
    beq tx
    ldrh r1, [r6,#36]         @ payload after 12+24 bytes
    str r1, [r5]
    add r7, r7, #1
    str r7, [r5,#4]
    mov r1, #1
    strh r1, [r0,#0x10]
    orr r1, r1, #0x8000
    strh r1, [r0,#0x30]       @ reset write cursor
tx:
    subs r8, r8, #1
    bgt again
    mov r8, #0x2000
    ldrh r1, [r4]
    mvn r1, r1
    and r1, r1, #3
    str r1, [r5,#8]
    strh r1, [r3,#26]
    strh r1, [r3,#36]
    mov r1, #0
    strh r1, [r3,#4]
    mov r1, #0x8800
    strh r1, [r0,#0xa0]       @ transmit from 0x5000
    b again
    .ltorg
