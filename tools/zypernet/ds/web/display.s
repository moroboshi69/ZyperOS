@ SPDX-License-Identifier: GPL-3.0-only
@ Original two-screen probe. Build .text for ARM9 and .arm7 for ARM7.
.syntax unified
.arm
.text
    mov r0, #0x04000000
    mov r1, #0x05000000
    add r2, r0, #0x1000
    add r3, r1, #0x400
    mov r4, #0x10000
    str r4, [r0]
    str r4, [r2]
    mov r8, #0x02100000
lcds:
    ldrh r5, [r0, #6]
    cmp r5, #96
    movlo r6, #31
    movhs r6, #0x3e0
    mov r7, #0x7c00
    orrhs r7, r7, #31
    ldr r9, [r8]
    tst r9, #64
    orreq r7, r7, #0x3e0
    strh r6, [r1]
    strh r7, [r3]
    b lcds
.section .arm7,"ax"
    mov r0, #0x04000000
    add r0, r0, #0x100
    mov r1, #0x02100000
pen:
    ldrh r2, [r0, #0x36]
    str r2, [r1]
    b pen
