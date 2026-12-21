#include "si_bank_layout.h"

    .section .rodata.accu64.after_scopes.final.15.si_bank_aperture,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .p2align 5
    .globl accu_sba_code, accu_sba_offer, accu_sba_full, accu_sba_short
    .globl accu_sba_code_end, accu_sba_nop

accu_sba_code:
    or    $v1,$ra,$zero
    bal   1f
     nop
1:  addiu $t0,$ra,accu_sba_code-1b
    addiu $t1,$t0,SBA_CODE_BYTES
2:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,2b
     nop

    lw    $a1,SBA_RING($a0)
    lw    $a2,SBA_PHASE($a0)
    lw    $a3,SBA_AGE($a0)
    lw    $t1,SBA_KIND($a0)
    lui   $t3,0xa480
    lui   $t4,0x1fc0
    ori   $t4,$t4,0x07c0
    lui   $t5,0xa470
    sync
    mfc0  $t0,$9
    addiu $t0,$t0,SBA_QUIET
3:  mfc0  $t2,$9
    subu  $t2,$t2,$t0
    bltz  $t2,3b
     nop

    lw    $t5,16($t5)
    beqz  $a2,5f
     nop
4:  addiu $a2,$a2,-1
    nop
    nop
    bnez  $a2,4b
     nop
5:
    /* VR4300 User's Manual §6.3.3. Retain both sides of the offer.
       The NOP arm has the same issue PC and no RD64B transaction. */
    mfc0  $t6,$9
    nop
accu_sba_offer:
    sw    $t4,4($t3)
    mfc0  $t7,$9
    addu  $t0,$t7,$a3
6:  mfc0  $t2,$9
    subu  $t2,$t2,$t0
    bltz  $t2,6b
     nop

    beqz  $t1,.Ltrain
     addiu $t0,$zero,256
    xori  $t2,$t1,SBA_SHORT
    bnez  $t2,.Lwatch
     nop
    mfc0  $t8,$9
    nop
    nop
accu_sba_short:
    .rept 4
      lw  $a1,0($a1)
    .endr
    mfc0  $t9,$9
    b     .Lrecord
     nop

.Ltrain:
    mfc0  $t8,$9
    nop
    nop
accu_sba_full:
    /* Same dependent loads and branch cadence as #997. */
    .rept 16
      lw  $a1,0($a1)
    .endr
    addiu $t0,$t0,-1
    bnez  $t0,accu_sba_full
     nop
    or    $t2,$a1,$zero
    mfc0  $t9,$9
    b     .Lrecord
     nop

.Lwatch:
    mfc0  $t8,$9
    or    $t9,$t8,$zero
.Lrecord:
    sw    $t6,SBA_OFFER_LO($a0)
    sw    $t7,SBA_OFFER_HI($a0)
    sw    $t8,SBA_OPEN($a0)
    sw    $t9,SBA_CLOSE($a0)
    sw    $a1,SBA_FINAL($a0)
    sw    $t5,SBA_RI($a0)
    jr    $v1
     nop

    .org accu_sba_code + SBA_CODE_BYTES
accu_sba_code_end:
accu_sba_nop:
    nop
    .set pop
