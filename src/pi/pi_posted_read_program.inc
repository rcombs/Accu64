#include "pi_posted_read_layout.h"

    .balign 32
    .globl mar_image,mar_end,mar_slots,mar_early,mar_late,mar_origin
mar_image:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s0,$a0
    li      $t0,PAR_CODE
    addiu   $t1,$t0,mar_end-mar_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $a3,MAR_PHASE($s0)
    lw      $a0,MAR_ADDRESS($s0)
    lw      $a1,MAR_PRIME($s0)
    li      $v1,PAS_RAM|0x20000000
    li      $t1,PAS_WRITTEN
    move    $v0,$zero

    /* Finish the RI snapshot and all work-record traffic before the last
       deliberate RDRAM access. The primer and the phase gate stay in cache. */
    lui     $t0,0xa470
    lw      $t5,16($t0)
    mfc0    $t8,$9
    ori     $t7,$zero,PAS_RI_LIMIT
    addu    $t8,$t8,$t7
    lui     $t9,1
2:  mfc0    $t2,$9
    lw      $t6,16($t0)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,3f
     and    $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    b       .Lmar_settle
     sw     $t6,MAR_EDGE+8($s0)
4:  sw      $t2,MAR_EDGE($s0)
    sw      $t3,MAR_EDGE+4($s0)
    sw      $t6,MAR_EDGE+8($s0)
.Lmar_settle:
    sync
    addiu   $t6,$t3,PAR_RI_AGE
5:  mfc0    $t8,$9
    subu    $t8,$t8,$t6
    bltz    $t8,5b
     nop

    mfc0    $s1,$9
    lw      $s3,0($a1)
    or      $s3,$s3,$zero
    mfc0    $s2,$9
    li      $t9,PAR_CODE
    addiu   $t9,$t9,.Lmar_runway-mar_image+20
    accu_count_phase_jump
.Lmar_runway:
    .rept   5
    nop
    .endr
    b       .Lmar_body
     nop

    /* Match the common gate's path to the first Count witness. The last
       LW remains at one PC while the equally sized train slides earlier. */
    .org mar_image+MAR_ORIGIN_PC-24
.Lmar_body:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
mar_origin:
    mfc0    $t0,$9
mar_slots:
    .rept   MAR_MAX_GAP+MAR_STORE_SLOTS+2
    nop
    .endr

    /* VR4300 User's Manual §§4.9 and 11.3.2. A NOP or LW is followed
       by the same dependent use. The preceding and following Count
       samples recover the halves without a fence inside the interval. */
    mfc0    $a2,$9
    mfc0    $s4,$9
mar_early:
    nop
    or      $v0,$v0,$zero
    mfc0    $s5,$9
    mfc0    $a3,$9

    addiu   $t7,$t0,MAR_LATE_AGE
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,6b
     nop
    mfc0    $t7,$9
    mfc0    $t8,$9
mar_late:
    nop
    or      $v0,$v0,$zero
    mfc0    $t9,$9
    mfc0    $a1,$9
    sync

    sw      $s1,MAR_PRIMER($s0)
    sw      $s2,MAR_PRIMER+4($s0)
    sw      $s3,MAR_PRIMER+8($s0)
    sw      $t5,MAR_ORIGIN($s0)
    sw      $t6,MAR_ORIGIN+4($s0)
    sw      $t0,MAR_ORIGIN+8($s0)
    sw      $t3,MAR_STORE($s0)
    sw      $t4,MAR_STORE+4($s0)
    sw      $a2,MAR_EARLY($s0)
    sw      $s4,MAR_EARLY+4($s0)
    sw      $s5,MAR_EARLY+8($s0)
    sw      $a3,MAR_EARLY+12($s0)
    sw      $t7,MAR_LATE($s0)
    sw      $t8,MAR_LATE+4($s0)
    sw      $t9,MAR_LATE+8($s0)
    sw      $a1,MAR_LATE+12($s0)
    sw      $v0,MAR_VALUE($s0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
mar_end:
