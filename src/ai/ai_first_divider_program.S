#include "ai_first_divider_layout.h"

    .set mips3
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.122.ai_first_divider_program,"a",@progbits
    .balign 32
    .globl accu_ai_first_divider_program

/* VR4300 User's Manual §6.3.3. The free-running Count clock increments
   every other PClock. Keep the shared middle stamp between STATUS loads. */
    .macro afd_pair reg
    mfc0    $t0,$9
    lw      $t1,12($t9)
    mfc0    $t2,$9
    lw      $t3,12($t9)
    mfc0    $t4,$9
    sw      $t0,0(\reg)
    sw      $t1,4(\reg)
    sw      $t2,8(\reg)
    sw      $t3,12(\reg)
    sw      $t4,16(\reg)
    .endm

    .macro afd_wait due
1:  mfc0    $t0,$9
    subu    $t1,$t0,\due
    bltz    $t1,1b
     nop
    .endm

    .macro afd_offer
    lw      $t7,AFD_OFFER_AT($a0)
    lw      $t6,AFD_ADDRESS($a0)
    ori     $t5,$zero,1
    bnez    $t8,13f
     mfc0   $t0,$9
    b       14f
     sw     $t5,8($t9)
13: b       14f
     nop
14:
    sync
    mfc0    $t1,$9
    sw      $t0,AFD_ENABLE($a0)
    sw      $t1,AFD_ENABLE+4($a0)
    sw      $t6,0($t9)
    sync
    lui     $t8,0xa440
    ori     $t5,$zero,AFD_PCM_BYTES
    afd_wait $t7
    lw      $t0,16($t8)
    sw      $t0,AFD_BEAM_BEFORE($a0)
    addiu   $a1,$a0,AFD_COUNTER
    afd_pair $a1
    mfc0    $t0,$9
    sw      $t5,4($t9)
    sync
    mfc0    $t1,$9
    mfc0    $t2,$9
    lw      $t3,4($t9)
    mfc0    $t4,$9
    sw      $t0,AFD_OFFER($a0)
    sw      $t1,AFD_OFFER+4($a0)
    sw      $t2,AFD_OPEN_LEN($a0)
    sw      $t3,AFD_OPEN_LEN+4($a0)
    sw      $t4,AFD_OPEN_LEN+8($a0)
    lw      $t0,16($t8)
    sw      $t0,AFD_BEAM_AFTER($a0)
    lui     $t6,0xa430
    mfc0    $t0,$9
    lw      $t1,8($t6)
    mfc0    $t2,$9
    sw      $t0,AFD_OPEN_MI($a0)
    sw      $t1,AFD_OPEN_MI+4($a0)
    sw      $t2,AFD_OPEN_MI+8($a0)

    /* At these cuts the initial two prefetches have passed. Keep a
       last-old and first-lower bracket for each subsequent LEN step. */
    addiu   $a1,$a0,AFD_CUT
    ori     $a2,$zero,2
    ori     $a3,$zero,AFD_PCM_BYTES-16
    addiu   $t7,$t7,19000
9:  move    $t5,$zero
    move    $t6,$zero
    move    $t8,$zero
    .balign 32
10: mfc0    $t0,$9
    lw      $t1,4($t9)
    mfc0    $t2,$9
    sltu    $t3,$t1,$a3
    bnez    $t3,12f
     subu   $t4,$t2,$t7
    bne     $t1,$a3,11f
     nop
    move    $t5,$t0
    move    $t6,$t2
    move    $t8,$t1
11: bltz    $t4,10b
     nop
12: sw      $t5,0($a1)
    sw      $t8,4($a1)
    sw      $t6,8($a1)
    sw      $t0,12($a1)
    sw      $t1,16($a1)
    sw      $t2,20($a1)
    mfc0    $t0,$9
    lw      $t1,12($t9)
    mfc0    $t2,$9
    sw      $t0,24($a1)
    sw      $t1,28($a1)
    sw      $t2,32($a1)
    addiu   $a2,$a2,-1
    addiu   $a3,$a3,-8
    bnez    $a2,9b
     addiu  $a1,$a1,AFD_CUT_BYTES
    jr      $v1
     nop
    .endm

accu_ai_first_divider_program:
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_ai_first_divider_program-1b
    addiu   $t1,$t0,AFD_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    lui     $t9,0xa450
    lw      $t8,AFD_MODE($a0)
    lw      $t7,AFD_START_AT($a0)
    lw      $t6,AFD_BITRATE($a0)
    ori     $t5,$zero,1520
    addiu   $a1,$a0,AFD_PAIRS
    ori     $a2,$zero,AFD_PRE_PAIRS
    afd_wait $t7
3:  afd_pair $a1
    addiu   $a2,$a2,-1
    bnez    $a2,3b
     addiu  $a1,$a1,20

    /* Mode 1 reserves the DACRATE store slot as a sham. Only the
       opening mode programs BITRATE. Neither trace has an intervening
       register load outside the recorded STATUS pairs. */
    ori     $t7,$zero,1
    beq     $t8,$t7,4f
     mfc0   $t0,$9
    b       5f
     sw     $t5,16($t9)
4:  b       5f
     nop
5:  sync
    mfc0    $t1,$9
    bnez    $t8,6f
     mfc0   $t2,$9
    b       7f
     sw     $t6,20($t9)
6:  b       7f
     nop
7:  sync
    mfc0    $t3,$9
    sw      $t0,AFD_DAC($a0)
    sw      $t1,AFD_DAC+4($a0)
    sw      $t2,AFD_BIT($a0)
    sw      $t3,AFD_BIT+4($a0)
    ori     $a2,$zero,AFD_POST_PAIRS
8:  afd_pair $a1
    addiu   $a2,$a2,-1
    bnez    $a2,8b
     addiu  $a1,$a1,20

    afd_offer
    .org accu_ai_first_divider_program + AFD_CODE_BYTES

    .section .rodata.accu64.after_scopes.final.123.ai_write_order_program,"a",@progbits
    .balign 32
    .globl accu_ai_write_order_program

/* All arms execute the same three BITRATE slots. A single slot writes
   BITRATE and the other two execute the matched branch with a NOP. */
    .macro awo_bit mode, result
    ori     $t4,$zero,\mode
    bne     $t8,$t4,.Lsham\@
     mfc0   $t0,$9
    b       .Ldone\@
     sw     $t6,20($t9)
.Lsham\@:
    b       .Ldone\@
     nop
.Ldone\@:
    sync
    mfc0    $t1,$9
    sw      $t0,\result($a0)
    sw      $t1,\result+4($a0)
    .endm

    .macro awo_status age, offset
    addiu   $t7,$v0,\age
    addiu   $a1,$a0,AWO_APERTURES+\offset
    afd_wait $t7
    afd_pair $a1
    .endm

accu_ai_write_order_program:
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_ai_write_order_program-1b
    addiu   $t1,$t0,AWO_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t9,0xa450
    lw      $t8,AFD_MODE($a0)
    lw      $t6,AFD_BITRATE($a0)
    lw      $t5,AWO_RATE($a0)
    lw      $v0,AFD_START_AT($a0)

    addiu   $t7,$v0,-512
    addiu   $a1,$a0,AFD_PAIRS
    afd_wait $t7
    afd_pair $a1
    addiu   $t7,$v0,AWO_PRESET_AGE
    afd_wait $t7
    awo_bit 0, 24
    addiu   $t7,$v0,-144
    addiu   $a1,$a0,AFD_PAIRS+20
    afd_wait $t7
    afd_pair $a1

    /* The first DACRATE write has the same PC and retrace gate in
       every selector. Keep its opening stamp for the later gates. */
    afd_wait $v0
    mfc0    $v0,$9
    sw      $t5,16($t9)
    sync
    mfc0    $t1,$9
    sw      $v0,AFD_DAC($a0)
    sw      $t1,AFD_DAC+4($a0)

    lw      $t7,AWO_FIRST_DELAY($a0)
    addiu   $a1,$a0,AWO_APERTURES
    addu    $t7,$t7,$v0
    afd_wait $t7
    afd_pair $a1
    addiu   $t7,$v0,AWO_EARLY_AGE
    afd_wait $t7
    awo_bit 1, AFD_BIT
    awo_status 140, 20
    awo_status 300, 40
    addiu   $t7,$v0,AWO_LATE_AGE
    afd_wait $t7
    awo_bit 2, AWO_LATE_BIT
    awo_status 445, 60

    addiu   $t7,$v0,AWO_DENSE_AGE
    addiu   $a1,$a0,AFD_PAIRS+AFD_PRE_PAIRS*20
    ori     $a2,$zero,AFD_POST_PAIRS
    afd_wait $t7
3:  afd_pair $a1
    addiu   $a2,$a2,-1
    bnez    $a2,3b
     addiu  $a1,$a1,20

    move    $t8,$zero
    afd_offer
    .org accu_ai_write_order_program + AWO_CODE_BYTES
