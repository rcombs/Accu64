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

    /* A2 is the fixed copied base. A1 is the residency mask, not a
       choice of branch path. Only the TLBP result controls that branch. */
    .org tlb_probe_timing_image+0x120
tlb_probe_timing_entry:
    move  $t7,$a3
    cache 0x14,0x00($a2)
    cache 0x14,0x20($a2)
    /* The second TLBR-path line always starts resident. Only the
       fall-through entry line and common return line are treatments. */
    cache 0x14,0x60($a2)
    andi  $a3,$a1,1
    bnez  $a3,.Lfill_fall
     nop
    b     .Lcheck_return
     cache 0x10,0x40($a2)
.Lfill_fall:
    cache 0x14,0x40($a2)
.Lcheck_return:
    andi  $a3,$a1,2
    bnez  $a3,.Lfill_return
     nop
    b     .Lready
     cache 0x10,0x80($a2)
.Lfill_return:
    cache 0x14,0x80($a2)
.Lready:
    /* Reacquire the same Count age after the residency treatments. */
    mfc0  $a3,$9
    subu  $a3,$a3,$t7
    bltz  $a3,.Lready
     nop
    move  $t2,$zero
    move  $t3,$zero
    move  $t8,$zero
    move  $t9,$zero
    /* Opening triplet, including the branch to the fixed probe line. */
    .balign 32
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
