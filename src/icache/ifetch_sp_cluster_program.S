#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_train_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_cluster,"a",@progbits
    .balign 32
    .globl scl_body, scl_slots, scl_bank_probe
scl_body:
    /* Match the SML1 caller and fixed trip geometry. VR4300 UM
       §§4.3, 4.9 and 6.3.3 describe the branch delay slot, posted
       writes and Count. The loop contains no clock reads. */
    mfc0    $t9,$9
    lui     $t2,0xa400
    move    $t6,$s3
    ori     $v0,$zero,SML_POISON1
    move    $v1,$zero
    .rept SML_PREFIX-5
    or      $t8,$s6,$zero
    .endr
.Lcluster:
    .rept SCL_SUM
    or      $t8,$s6,$zero
    .endr
    /* Check every loaded value well after its service. The ALU slot
       immediately following the LW is independent in every arm. */
    addu    $v1,$v1,$v0
    .rept SML_TRIP-SCL_SUM-4
    or      $t8,$s6,$zero
    .endr
    addiu   $t6,$t6,-1
    bnez    $t6,.Lcluster
     or     $t8,$s6,$zero
    mfc0    $a2,$9
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    ori     $a1,$zero,SCR_TAG
    jr      $ra
     move   $a3,$t6
    .org scl_body+SCR_BODY_BYTES
scl_slots:
    sw      $s6,SML_DEST & 0xffff($t2)
    lw      $v0,SML_SOURCE & 0xffff($t2)
    ori     $t6,$zero,0

    /* Copy this poll beside the absolute runner. Warm the entire image
       before taking the rising bracket, as in the shared SCR runner. */
    .balign 32
scl_bank_probe:
    li      $t0,SCL_BANK_CODE
    addiu   $t1,$t0,SCL_BANK_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    sru_refresh_poll
    sw      $v0,0($a0)
    sw      $t7,4($a0)
    lw      $t0,16($t9)
    sw      $t0,8($a0)
    jr      $ra
     move   $v0,$v1
    .org scl_bank_probe+SCL_BANK_BYTES
    .set pop
