#include "dirty_ld_context_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl dlr_image, dlr_end, dlr_body, dlr_close, dlr_report
    .macro dlr_tags offset
    addiu   $t0,$s0,\offset
    move    $t1,$s1
    move    $t2,$s3
1:  cache   0x05,0($t1)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,0($t0)
    addiu   $t1,$t1,16
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     addiu  $t0,$t0,4
    cache   0x05,0($s2)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\offset+4*DLR_SLOTS($s0)
    .endm

dlr_image:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s0,$a0
    li      $s1,DLR_FRAME
    li      $s2,DLR_TAIL
    lw      $s3,DLR_LINES($s0)
    lw      $s4,DLR_STATE($s0)
    lw      $s5,DLR_VICTIM($s0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,DLR_TAG_SAVE($s0)
    sw      $t1,DLR_TAG_SAVE+4($s0)

    li      $t0,CLR_RUNNER
    addiu   $t1,$t0,dlr_end-dlr_image
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* Prepare demand indices after the caller has touched its stack.
       Slot 1 is always resident in a multi-line prefix. */
    cache   0x01,0($s2)       /* Start the trailing demand with an invalid index. */
    move    $t0,$zero
    li      $t5,DLR_DIRT
3:  sll     $t1,$t0,4
    ori     $t2,$zero,1
    beq     $t0,$t2,4f
     addu   $t3,$s1,$t1
    beqz    $s4,4f
     nop
    addu    $t3,$s5,$t1
    xori    $t2,$s4,2
    bnez    $t2,4f
     nop
    sw      $t5,0($t3)
    b       5f
     nop
4:  lw      $t4,0($t3)
5:  addiu   $t0,$t0,1
    bne     $t0,$s3,3b
     nop
    dlr_tags DLR_PRE

    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,DLR_RI_LIMIT
    addu    $t8,$t8,$t7
    lui     $t9,1
6:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,7f
     and    $t7,$t6,$t9
    bnez    $t7,8f
     nop
7:  subu    $t7,$t3,$t8
    bltz    $t7,6b
     move   $t5,$t6
    /* Keep timings even if a reference does not expose the RI edge.
       Empty edge stamps keep this visit out of the physical grade. */
    b       9f
     sw     $t6,DLR_RI+8($s0)
8:  sw      $t2,DLR_RI($s0)
    sw      $t3,DLR_RI+4($s0)
    sw      $t6,DLR_RI+8($s0)
9:  lw      $t6,DLR_AGE($s0)
    lw      $a3,DLR_PHASE($s0)
    lw      $s4,DLR_ORIGIN($s0)
    addu    $t6,$t6,$t3
    sync
    move    $v1,$zero
10: mfc0    $t8,$9
    subu    $t8,$t8,$t6
    bltz    $t8,10b
     nop

    li      $t9,CLR_RUNNER
    addiu   $t9,$t9,.Ldlr_runway-dlr_image+20
    accu_count_phase_jump $s4
.Ldlr_runway:
    .rept 5
    nop
    .endr
    b       .Ldlr_open
     nop
    .balign 32
.Ldlr_open:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
dlr_body:
    /* Every installed prefix starts here. VR4300 UM §§4.9, 11.3.2
       allow continuation while a dirty victim is still buffered. */
    .space 4 * (DLR_SLOTS * 2 + 5)
dlr_report:
    sync
    mfc0    $a3,$9
    mfc0    $t2,$9
    lw      $t3,16($a2)
    mfc0    $t4,$9
    lui     $t0,0xa440
    lw      $t0,16($t0)
    sw      $t0,DLR_BEAM($s0)
    sw      $t5,DLR_STAMPS($s0)
    sw      $t6,DLR_STAMPS+4($s0)
    sw      $t7,DLR_STAMPS+8($s0)
    sw      $t8,DLR_STAMPS+12($s0)
    sw      $t9,DLR_STAMPS+16($s0)
    sw      $a3,DLR_STAMPS+20($s0)
    sw      $t2,DLR_RI+12($s0)
    sw      $t4,DLR_RI+16($s0)
    sw      $t3,DLR_RI+20($s0)
    sd      $v0,DLR_VALUES($s0)
    sd      $v1,DLR_VALUES+8($s0)
    sd      $a1,DLR_VALUES+16($s0)
    dlr_tags DLR_POST
    lw      $t0,DLR_TAG_SAVE($s0)
    lw      $t1,DLR_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48

dlr_close:
    mfc0    $t8,$9
    ld      $a1,0($s2)
    mfc0    $t9,$9
    nop
    nop
    .balign 32
dlr_end:
    .set pop
