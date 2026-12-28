/* SPDX-License-Identifier: MIT
 * The ROM jumps here, not through the Zephyr runtime. No shared stack,
 * register windows, TLS or OS vectors. Every exception parks the worker;
 * the panel timeout bounds recovery even if the trap cannot run. */
.section .iram1.twin_entry,"ax",@progbits
.balign 1024
.global twin_vectors
twin_vectors:
.begin no-transform
.rept 16
    j .Lfault
    .space 61
.endr
.end no-transform
.balign 4
.Lstack: .word twin_stack + 2560
.Lbase:  .word twin_vectors
.Lflag:  .word twin_fault
.Lproc:  .word twin_worker
.global twin_entry
twin_entry:
    rsil a2, 15
    movi a2, 0
    wsr.intenable a2
    l32r a1, .Lstack
    l32r a2, .Lbase
    wsr.vecbase a2
    movi a2, 0x2f
    wsr.ps a2
    rsync
    l32r a2, .Lproc
    callx0 a2
.Lfault:
    l32r a2, .Lflag
    movi a3, 1
    s32i a3, a2, 0
    memw
.Lpark:
    j .Lpark
