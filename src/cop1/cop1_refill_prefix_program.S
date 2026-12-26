#include "cop1_refill_overlap_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.132.refill_prefix,"a",@progbits
    .balign 32
    .globl rso_prefix_image,rso_prefix_end,rso_prefix_body,rso_prefix_save,rso_prefix_resume,rso_prefix_abort
    .globl rso_phase_body

    .macro rso_prefix_bank
    mfc0    $t0,$9
    lw      $t1,16($t9)
    mfc0    $t2,$9
    xor     $t3,$t1,$k0
    sll     $t3,$t3,15
    bgez    $t3,.Lbank_same\@
     nop
    move    $v0,$k1
    move    $v1,$t2
.Lbank_same\@:
    move    $k1,$t0
    move    $k0,$t1
    .endm

    .macro prefix_begin bytes
    /* Enter after RSO1 prepared all tags and warmed its original image.
       This observer occupies disjoint I-cache indices. */
    li      $t0,RSPX_CODE
    addiu   $t1,$t0,\bytes
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $a3,0xa440
    lui     $t9,0xa470
    mfc0    $t8,$9
    lui     $t0,0x0020
    addu    $t8,$t8,$t0
    /* Enter one line ahead of the preceding VI sample so that the
       latest BANK edge before the offer is seen in the same poll. */
.Lprevious_line\@:
    lw      $t1,16($a3)
    mfc0    $t0,$9
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,DCT_BEAM-4
    beqz    $t1,.Lbegin\@
     subu   $t0,$t0,$t8
    bltz    $t0,.Lprevious_line\@
     nop
    b       .Lfailed
     nop
.Lbegin\@:
    mfc0    $k1,$9
    lw      $k0,16($t9)
    move    $v0,$zero
    move    $v1,$zero
    move    $t5,$zero
    move    $t6,$zero
    .endm

    .macro prefix_beam from,to
.Ledges\@:
    rso_prefix_bank
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    andi    $t3,$t5,0x3fe
    xori    $t3,$t3,\from
    andi    $t4,$t1,0x3fe
    xori    $t4,$t4,\to
    or      $t3,$t3,$t4
    beqz    $t3,.Ledge\@
     subu   $t3,$t2,$t8
    bgez    $t3,.Lfailed
     move   $t5,$t1
    b       .Ledges\@
     move   $t6,$t0
.Ledge\@:
    .endm

rso_prefix_image:
    prefix_begin RSPX_BEAM_ENTRY
    prefix_beam DCT_BEAM-2,DCT_BEAM
    sw      $t5,DCT_EDGE+0($s0)
    sw      $t1,DCT_EDGE+4($s0)
    sw      $t6,DCT_EDGE+8($s0)
    sw      $t2,DCT_EDGE+12($s0)
    srl     $t3,$a1,16
    addu    $a0,$t2,$t3
    addiu   $a0,$a0,DCT_LAUNCH
    addiu   $t4,$a0,-128
3:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,3b
     nop
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    sw      $t0,DCT_BEFORE+0($s0)
    sw      $t1,DCT_BEFORE+4($s0)
    sw      $t2,DCT_BEFORE+8($s0)
    /* BANK can turn after VI has already entered the line. Keep this
       second poll outside the timed body and take the latest edge. */
    addiu   $t4,$a0,-88
5:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,5b
     nop
    sw      $v0,RSPX_RI_LO($s0)
    sw      $v1,RSPX_RI_HI($s0)
    beq     $v0,$v1,.Lfailed
     sw     $k0,RSPX_RI_BEFORE($s0)
    lw      $k1,RSPX_ORIGIN($s0)
    lw      $a3,RSPX_PHASE($s0)
    lw      $a1,RSPX_RECORDS($s0)

    /* The guard in the first demand page is the last deliberate RDRAM
       access before the train. The replacement sequence is unchanged
       (VR4300 UM §11.3.2, Table 11-1). */
    lui     $t0,0x2000
    or      $t0,$t0,$s1
    sync
    lw      $t1,-4($t0)
    sw      $t1,RSPX_PRIME($s0)
    addiu   $t4,$a0,-30
4:  mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,4b
     nop
    li      $t9,RSPX_CODE
    addiu   $t9,$t9,.Lrunway-rso_prefix_image+20
    accu_count_phase_jump $k1

.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    mfc0    $v0,$9
    lui     $a3,0xa440
    nop
    mfc0    $v1,$9
    move    $t4,$zero
    move    $t5,$zero
    move    $t7,$zero
    move    $t8,$zero
    mfc0    $s5,$9
    nop
rso_prefix_body:
    nop                             /* Installed J to the original first LW. */
    nop

rso_prefix_save:
    /* The original issue and ordered stamps are already closed. */
    sw      $s5,DCT_OPEN+0($s0)
    sw      $v0,RSPX_PHASE($s0)
    sw      $v1,RSPX_RECORDS($s0)
    lui     $k0,0xa470
    lw      $k1,16($k0)
    sw      $k1,RSPX_RI_AFTER($s0)
rso_prefix_resume:
    nop                             /* Installed J to the original observer. */
    nop
.Lfailed:
    addiu   $v0,$zero,1
rso_prefix_abort:
    nop                             /* Installed J to the original restore. */
    nop

    .org rso_prefix_image+RSPX_BEAM_ENTRY
    prefix_begin RSPX_CODE_BYTES
    lw      $t0,RSPX_ORIGIN($s0)
    lw      $t0,RSPX_RI_HI($s0)
    lw      $t0,RSPX_BEAM_LO($s0)
    prefix_beam DCT_BEAM-4,DCT_BEAM-2

    /* Observe RI throughout the preceding line. Pause MMIO just before
       line 192 so CP0 Cause brackets the fresh VI compare directly. */
    sw      $zero,16($a3)
    lui     $t0,0xa430
    ori     $t1,$zero,0x80          /* Enable VI alone on MI/IP2. */
    sw      $t1,12($t0)
    addiu   $t4,$t2,2979-96
1:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,1b
     nop
    mfc0    $t0,$9
    lw      $t1,16($a3)
    sw      $t0,RSPX_BEAM_LO($s0)
    sw      $t1,DCT_EDGE+0($s0)
    /* Keep polling BANK after the last CURRENT read. Only the final
       part of the line has an RI blind interval during Cause polling. */
    addiu   $t4,$t4,24
6:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,6b
     nop
    mfc0    $t6,$9
    mfc0    $t1,$13
    andi    $t2,$t1,0x400
    bnez    $t2,.Lphase_failed
     sw     $t1,RSPX_CAUSE_CLEAR($s0)
    addiu   $t4,$t4,232
    /* Bound the transition with the Count before the last clear read
       and the Count after the first asserted read. */
2:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t7,$9
    andi    $t2,$t1,0x400
    bnez    $t2,3f
     subu   $t2,$t7,$t4
    bltz    $t2,2b
     move   $t6,$t0
    b       .Lphase_failed
     nop
3:  sw      $t1,RSPX_CAUSE_RISE($s0)
    sw      $t6,DCT_EDGE+8($s0)
    sw      $t7,DCT_EDGE+12($s0)
    sra     $t0,$a1,16
    addu    $a0,$t7,$t0
    addiu   $a0,$a0,DCT_LAUNCH
    rso_prefix_bank
    lw      $t1,16($a3)
    mfc0    $t2,$9
    sw      $t1,DCT_EDGE+4($s0)
    sw      $t2,RSPX_BEAM_HI($s0)
    lui     $t0,0xa430
    ori     $t1,$zero,0x40
    sw      $t1,12($t0)

    addiu   $t4,$a0,-120
4:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,4b
     nop
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    sw      $t0,DCT_BEFORE+0($s0)
    sw      $t1,DCT_BEFORE+4($s0)
    sw      $t2,DCT_BEFORE+8($s0)
    addiu   $t4,$a0,-88
5:  rso_prefix_bank
    subu    $t3,$t2,$t4
    bltz    $t3,5b
     nop
    sw      $v0,RSPX_RI_LO($s0)
    sw      $v1,RSPX_RI_HI($s0)
    beq     $v0,$v1,.Lfailed
     sw     $k0,RSPX_RI_BEFORE($s0)
    lw      $k1,RSPX_ORIGIN($s0)
    lw      $a3,RSPX_PHASE($s0)
    lw      $a1,RSPX_RECORDS($s0)

    /* Retain the same row prime and opening triplet as the legacy
       observer. After the prime, all instructions and live data are
       in warmed scratch or registers through the last Count stamp. */
    lui     $t0,0x2000
    or      $t0,$t0,$s1
    sync
    lw      $t1,-4($t0)
    sw      $t1,RSPX_PRIME($s0)
    addiu   $a0,$a0,-7
    li      $t9,RSPX_CODE
    addiu   $t9,$t9,.Lphase_runway-rso_prefix_image+20
    accu_count_phase_jump $k1
.Lphase_runway:
    .rept 5
    nop
    .endr
    b       .Lphase_poll
     nop
    .balign 32
.Lphase_poll:
    /* Six clocks per iteration. The final poll is 14 clocks before
       the opening stamp, which preserves the selected phase at the first LW. */
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$a0
    nop
    bltz    $t0,.Lphase_poll
     nop
    mfc0    $v0,$9
    lui     $a3,0xa440
    nop
    mfc0    $v1,$9
    move    $t4,$zero
    move    $t5,$zero
    move    $t7,$zero
    move    $t8,$zero
    mfc0    $s5,$9
    nop
rso_phase_body:
    nop                             /* Installed J to the original first LW. */
    nop
.Lphase_failed:
    lui     $t0,0xa430
    ori     $t1,$zero,0x40
    b       .Lfailed
     sw     $t1,12($t0)

    .org rso_prefix_image+RSPX_CODE_BYTES
rso_prefix_end:
    .globl rso_prefix_tail
rso_prefix_tail:
    lw      $t9,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
    cache   0x05,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
    .set pop
