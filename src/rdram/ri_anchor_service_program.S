#include "ri_anchor_service_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rad_image,"a",@progbits
    .balign 32
    .globl rad_image,rad_target_lw,rad_target_use
    .globl rad_prior,rad_prior_lw,rad_prior_end,rad_prior_sham,rad_adjacent,rad_separated

    .macro read_bank lo,value,hi
    mfc0    \lo,$9
    lw      \value,0($s1)
    mfc0    \hi,$9
    .endm

rad_image:
    sd      $ra,RAD_SAVED($a0)
    sd      $s0,RAD_SAVED+8($a0)
    sd      $s1,RAD_SAVED+16($a0)
    sd      $s2,RAD_SAVED+24($a0)
    sd      $s3,RAD_SAVED+32($a0)
    sd      $s4,RAD_SAVED+40($a0)
    sd      $s5,RAD_SAVED+48($a0)
    sd      $s6,RAD_SAVED+56($a0)
    sd      $s7,RAD_SAVED+64($a0)
    move    $s0,$a0
    li      $s1,0xa4700010
    move    $s2,$a1
    lw      $s3,RAD_ORIGIN($s0)
    lw      $s4,RAD_LEAD($s0)
    lw      $s5,RAD_ENTRY($s0)
    lw      $s7,RAD_PHASE($s0)
    lw      $a3,RAD_BANK($s0)
    xori    $a3,$a3,1

    move    $t0,$s2
    addiu   $t1,$s2,RAD_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    read_bank $k0,$t8,$k1
    addiu   $v0,$s0,RAD_PRE
2:  bal     .Ledge
     nop
    srl     $t5,$t8,16
    andi    $t5,$t5,1
    bne     $t5,$a3,2b
     nop
    bal     .Ledge
     addiu  $v0,$v0,RAD_EDGE_BYTES

    /* Align the first opening to a point 17 Count before the
       scheduled second opening. The pulse's preceding bank
       bracket supplies a reference independent of both loads. */
    addu    $s6,$t2,$s4
    addiu   $s6,$s6,-RAD_GAP/2-10
    addiu   $s4,$t2,RAD_PERIOD+RAD_CONFIRM_COUNT
    addiu   $t1,$t2,RAD_PERIOD-RAD_PRIME_LEAD
    ori     $t0,$zero,1
    sw      $t0,RAD_STAGE($s0)
3:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t1
    bltz    $t0,3b
     nop
    li      $t1,RAD_PRIME
    lw      $a0,0($t1)
    or      $a0,$a0,$zero

    lui     $a1,1
    ori     $a2,$zero,2
    move    $a3,$s7
    addiu   $t9,$s2,.Lgate-rad_image+20
    accu_count_phase_jump $s3
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lpoll
     nop
    .balign 32
.Lpoll:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s6
    nop
    bltz    $v0,.Lpoll
     nop
    .rept 4
    nop
    .endr
    jr      $s5
     nop

    /* The installed predecessor body ends at the same target
       site in every arm. Only independent slots follow its
       closing triplet. Their known count recovers target half. */
    .org rad_image+RAD_TARGET-4
    mfc0    $t7,$9
rad_target_lw:
    lw      $t8,0($s1)
rad_target_use:
    nop
    nop
    mfc0    $v1,$9
    nop
    nop
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9

    /* Take one independent later read at the same BANK-relative
       deadline in each arm, before writing any trace fields. */
4:  mfc0    $s6,$9
    nop
    subu    $s6,$s6,$s4
    bltz    $s6,4b
     nop
    read_bank $s4,$s5,$s6
    sw      $s4,RAD_CONFIRM($s0)
    sw      $s5,RAD_CONFIRM+4($s0)
    sw      $s6,RAD_CONFIRM+8($s0)
    sw      $a0,RAD_PRIME_VALUE($s0)
    sw      $t0,RAD_OPEN($s0)
    sw      $t1,RAD_OPEN+4($s0)
    sw      $t2,RAD_OPEN+8($s0)
    sw      $t4,RAD_PRIOR_END($s0)
    sw      $t5,RAD_PRIOR_END+4($s0)
    sw      $t6,RAD_PRIOR_END+8($s0)
    sw      $t7,RAD_TARGET_OPEN($s0)
    sw      $v1,RAD_TARGET_END($s0)
    sw      $k0,RAD_TARGET_END+4($s0)
    sw      $k1,RAD_TARGET_END+8($s0)
    sw      $t3,RAD_PRIOR_WORD($s0)
    sw      $a3,RAD_PRIOR_USED($s0)
    sw      $t8,RAD_TARGET_WORD($s0)
    sw      $v0,RAD_TARGET_USED($s0)
    sw      $a2,RAD_COUNTER($s0)
    move    $k0,$s4
    move    $k1,$s6
    move    $t8,$s5
    bal     .Ledge
     addiu  $v0,$s0,RAD_POST
    bal     .Ledge
     addiu  $v0,$v0,RAD_EDGE_BYTES
    ori     $t0,$zero,2
    sw      $t0,RAD_STAGE($s0)

.Ldone:
    ld      $ra,RAD_SAVED($s0)
    ld      $s1,RAD_SAVED+16($s0)
    ld      $s2,RAD_SAVED+24($s0)
    ld      $s3,RAD_SAVED+32($s0)
    ld      $s4,RAD_SAVED+40($s0)
    ld      $s5,RAD_SAVED+48($s0)
    ld      $s6,RAD_SAVED+56($s0)
    ld      $s7,RAD_SAVED+64($s0)
    jr      $ra
     ld     $s0,RAD_SAVED+8($s0)

.Ledge:
    mfc0    $v1,$9
    addiu   $v1,$v1,24000
    .balign 32
5:  read_bank $t0,$t4,$t1
    xor     $t5,$t8,$t4
    sll     $t5,$t5,15
    bltz    $t5,6f
     subu   $t5,$t1,$v1
    move    $k0,$t0
    move    $k1,$t1
    bltz    $t5,5b
     move   $t8,$t4
    b       .Ldone
     nop
6:  sw      $k0,0($v0)
    sw      $t8,4($v0)
    sw      $k1,8($v0)
    sw      $t0,12($v0)
    sw      $t4,16($v0)
    sw      $t1,20($v0)
    subu    $t2,$t1,$k0
    srl     $t2,$t2,1
    addu    $t2,$t2,$k0
    move    $k0,$t0
    move    $k1,$t1
    jr      $ra
     move   $t8,$t4
    .org rad_image+RAD_CODE_BYTES

rad_prior:
    /* VR4300 User's Manual §§4.6.5 and 6.3.3. The matched
       ADDIU/AND path keeps the raw load in t3 as a witness. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
rad_prior_lw:
    lw      $t3,0($s1)
    addiu   $a2,$a2,-1
    and     $a3,$t3,$a1
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
rad_prior_end:
rad_prior_sham:
    ori     $t3,$zero,RAD_SHAM_WORD
rad_adjacent:
    or      $v0,$t8,$zero
    addiu   $a2,$a2,-1
rad_separated:
    addiu   $a2,$a2,-1
    and     $v0,$t8,$a1
    .set pop
