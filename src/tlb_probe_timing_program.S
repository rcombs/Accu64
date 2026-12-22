#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.tlb_probe_timing,"a",@progbits
    .balign 32
    .globl tlb_probe_timing_image, tlb_probe_timing_entry, tlb_probe_timing_end
tlb_probe_timing_image:
.Lprobe:
    mfc0  $t0,$9
    tlbp
    /* VR4300 UM Appendix B. Keep Index and memory references clear
       of the probe hazard before taking the real Index.P branch. */
    .rept 7
    nop
    .endr
    mfc0  $v0,$0
    mfc0  $t7,$9
    .rept 2
    nop
    .endr
    mfc0  $t1,$9
    bltz  $v0,.Lclose
     nop
.Lfall:
    mfc0  $t2,$9
    tlbr
    .rept 7
    nop
    .endr
    mfc0  $t3,$2
    mfc0  $t8,$3
    nop
    b     .Lclose
     mfc0 $t9,$9
    .org tlb_probe_timing_image+0x80
.Lclose:
    /* All three closing reads are within the first beat of this line.
       The second beat can still be arriving on a cold return. */
    mfc0  $a3,$9
    mfc0  $a1,$9
    mfc0  $t4,$9
    .rept 6
    nop
    .endr
    sw    $t5,36($a0)
    sw    $t6,40($a0)
    sw    $t7,44($a0)
    sw    $a1,48($a0)
    sw    $t4,52($a0)
    /* The phase gate also uses the hit-only registers. Publish zero
       for the instructions that the miss skipped. */
    bgez  $v0,.Lread_tag
     nop
    move  $t2,$zero
    move  $t3,$zero
    move  $t8,$zero
    move  $t9,$zero
.Lread_tag:
    mfc0  $v1,$28
    mfc0  $t4,$29
    nop
    nop
    cache 0x04,0x40($a2)
    nop
    nop
    nop
    mfc0  $a1,$28
    nop
    nop
    mtc0  $v1,$28
    mtc0  $t4,$29
    sw    $t0,0($a0)
    sw    $t1,4($a0)
    sw    $t2,8($a0)
    sw    $t9,12($a0)
    sw    $a3,16($a0)
    sw    $v0,20($a0)
    sw    $t3,24($a0)
    sw    $t8,28($a0)
    jr    $ra
     sw   $a1,32($a0)

    /* A2 is the fixed copied base, A1 the residency mask, and A3 the
       requested opening phase. Only TLBP determines the branch path. */
    .org tlb_probe_timing_image+0x140
tlb_probe_timing_entry:
    /* The two input words are replaced by the opening witnesses. */
    lw    $v1,36($a0)
    lw    $t8,40($a0)
    addiu $t0,$a2,.Lphase_gate-tlb_probe_timing_image
    addiu $t1,$a2,tlb_probe_timing_end-tlb_probe_timing_image
.Lwarm_gate:
    cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,.Lwarm_gate
     nop
    cache 0x14,0x00($a2)
    cache 0x14,0x20($a2)
    /* The second TLBR-path line always starts resident. Only the
       fall-through entry line and common return line are treatments. */
    cache 0x14,0x60($a2)
    andi  $t0,$a1,1
    bnez  $t0,.Lfill_fall
     nop
    b     .Lcheck_return
     cache 0x10,0x40($a2)
.Lfill_fall:
    cache 0x14,0x40($a2)
.Lcheck_return:
    andi  $t0,$a1,2
    bnez  $t0,.Lfill_return
     nop
    b     .Lready
     cache 0x10,0x80($a2)
.Lfill_return:
    cache 0x14,0x80($a2)
.Lready:
    /* Reacquire the same Count age after the residency treatments. */
    mfc0  $t0,$9
    subu  $t0,$t0,$v1
    bltz  $t0,.Lready
     nop
    b     .Lphase_gate
     nop

    .balign 32
.Lphase_gate:
    addiu $t9,$a2,.Lphase_branch-tlb_probe_timing_image
    accu_count_phase_jump $t8
    .balign 32
    nop
    .rept 5
    nop
    .endr
.Lphase_branch:
    b     .Lopening
     nop
    /* Opening triplet, including the branch to the fixed probe line. */
    .balign 32
.Lopening:
    mfc0  $t5,$9
    nop
    nop
    mfc0  $t6,$9
    nop
    nop
    b     .Lprobe
     nop
    .balign 32
tlb_probe_timing_end:
    .set pop
