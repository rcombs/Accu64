#include "pi_posted_store_layout.h"

    .balign 32
    .globl pas_image,pas_open,pas_offer,pas_early,pas_late,pas_end
pas_image:
    addiu   $sp,$sp,-24
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    move    $s0,$a0
    li      $t0,PAR_CODE
    addiu   $t1,$t0,pas_end-pas_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $a3,PAS_PHASE($s0)
    lw      $a1,PAS_COMMAND($s0)
    lw      $a2,PAS_PORT($s0)
    lw      $a0,PAS_PROBE($s0)
    li      $v1,PAS_RAM|0x20000000
    li      $t1,PAS_WRITTEN
    move    $v0,$zero
    move    $s1,$zero
    move    $s2,$zero

    /* Only read RI before the PI command or after completion.
       Select the same bank transition and age in each visit. */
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
     and     $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    /* Retain the command even if the bank never changes. Leave the
       edge brackets empty so the guest grade can reject the missing phase. */
    b       .Lpas_settle
     sw     $t6,PAS_RI+8($s0)
4:  sw      $t2,PAS_RI($s0)
    sw      $t3,PAS_RI+4($s0)
    sw      $t6,PAS_RI+8($s0)
.Lpas_settle:
    sync
    addiu   $t6,$t3,PAR_RI_AGE
5:  mfc0    $t8,$9
    subu    $t8,$t8,$t6
    bltz    $t8,5b
     nop
    li      $t9,PAR_CODE
    addiu   $t9,$t9,.Lpas_runway-pas_image+20
    accu_count_phase_jump
.Lpas_runway:
    .rept 5
    nop
    .endr
    b       .Lpas_body
     nop

    /* The branch lands fourteen instructions before the opening Count
       read, six more than the common phase gate's eight-slot path.
       VR4300 UM §4.9 allows the CPU to continue after an uncached store.
       The immediate SW/Count/SW/Count sequence fits in one 32-byte line. */
    .org pas_image+PAS_OPEN_PC-56
.Lpas_body:
    .org pas_image+PAS_OPEN_PC-32
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    .org pas_image+PAS_OPEN_PC
pas_open:
    mfc0    $t0,$9
pas_offer:
    sw      $a1,0($a2)
    mfc0    $t2,$9
pas_early:
    mfc0    $s1,$9
    nop                         /* Optional PI_STATUS or MI_INTR LW. */
    mfc0    $s2,$9

    /* The later sample follows an absolute deadline from the same
       opening stamp, even when the command's CPU bracket stretches. */
    addiu   $t7,$t0,PAS_LATE_AGE
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,6b
     nop
pas_late:
    mfc0    $t3,$9
    nop                         /* Optional stand-alone late LW. */
    mfc0    $t4,$9
    sync
    sw      $t5,PAS_STAMPS($s0)
    sw      $t6,PAS_STAMPS+4($s0)
    sw      $t0,PAS_STAMPS+8($s0)
    sw      $t2,PAS_STAMPS+12($s0)
    sw      $s1,PAS_OBSERVER($s0)
    sw      $s2,PAS_OBSERVER+4($s0)
    sw      $t3,PAS_OBSERVER+8($s0)
    sw      $t4,PAS_OBSERVER+12($s0)
    sw      $v0,PAS_OBSERVER+16($s0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    jr      $ra
     addiu  $sp,$sp,24
    .balign 32
pas_end:
