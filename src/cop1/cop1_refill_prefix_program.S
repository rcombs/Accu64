#include "cop1_refill_overlap_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.132.refill_prefix,"a",@progbits
    .balign 32
    .globl rso_prefix_image,rso_prefix_end,rso_prefix_body,rso_prefix_save,rso_prefix_resume,rso_prefix_abort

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

rso_prefix_image:
    /* Enter after RSO1 prepared all tags and warmed its original image.
       This observer occupies disjoint I-cache indices. */
    li      $t0,RSPX_CODE
    addiu   $t1,$t0,RSPX_CODE_BYTES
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
.Lprevious_line:
    lw      $t1,16($a3)
    mfc0    $t0,$9
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,DCT_BEAM-4
    beqz    $t1,.Lbegin
     subu   $t0,$t0,$t8
    bltz    $t0,.Lprevious_line
     nop
    b       .Lfailed
     nop
.Lbegin:
    mfc0    $k1,$9
    lw      $k0,16($t9)
    move    $v0,$zero
    move    $v1,$zero
    move    $t5,$zero
    move    $t6,$zero
.Ledges:
    rso_prefix_bank
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    andi    $t3,$t5,0x3fe
    xori    $t3,$t3,DCT_BEAM-2
    andi    $t4,$t1,0x3fe
    xori    $t4,$t4,DCT_BEAM
    or      $t3,$t3,$t4
    beqz    $t3,.Ledge
     subu   $t3,$t2,$t8
    bgez    $t3,.Lfailed
     move   $t5,$t1
    b       .Ledges
     move   $t6,$t0
.Ledge:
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
    .org rso_prefix_image+RSPX_CODE_BYTES
rso_prefix_end:
    .globl rso_prefix_tail
rso_prefix_tail:
    lw      $t9,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
    cache   0x05,DCT_RECORDS*DCT_STRIDE-DCT_LINE($s1)
    .set pop
