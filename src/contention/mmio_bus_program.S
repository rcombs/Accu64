#include "mmio_bus_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.mmio_bus_image,"a",@progbits
    .balign 32
    .globl accu_mbc_image,accu_mbc_image_end,accu_mbc_access,accu_mbc_witness
accu_mbc_image:
    addiu   $t0,$a1,accu_mbc_image_end-accu_mbc_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
.Lmbc_setup:
    lw      $t0,MBC_OFFER_ADDR($a0)
    lw      $t1,MBC_OFFER_DATA($a0)
    lw      $a1,MBC_TARGET($a0)
    lw      $a2,MBC_WITNESS($a0)
    lw      $t3,MBC_AGE($a0)
    lw      $t4,MBC_CUT($a0)
    lw      $v0,MBC_VALUE($a0)       /* Contender offer value in the DMA-pair scope. */
    sync
    mfc0    $t2,$9
    bnezl   $t0,2f
     sw     $t1,0($t0)
2:  sync
    mfc0    $t1,$9
    addu    $t3,$t3,$t2
    addu    $t4,$t4,$t2
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,3b
     nop

    /* VR4300 User's Manual §§4.6.5 and 6.3.3. Close only after
       the loaded value is usable. Two opening reads three CPU cycles
       apart recover the opening half of half-rate Count. */
    mfc0    $t7,$13
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t5,$9
    nop
accu_mbc_access:
    lw      $v0,0($a1)
    xor     $v0,$v0,$zero
    mfc0    $t6,$9
    mfc0    $t8,$13
    subu    $v1,$t5,$v1
    addiu   $v1,$v1,-1
    xori    $v1,$v1,1
    or      $t7,$t7,$v1          /* Cause bit 0 is reserved. Store the opening half there. */
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t4
    bltz    $t0,4b
     nop
    mfc0    $t0,$9
accu_mbc_witness:
    lw      $v1,0($a2)
    xor     $v1,$v1,$zero
    mfc0    $t9,$9
    sw      $t2,MBC_OFFER_LO($a0)
    sw      $t1,MBC_OFFER_HI($a0)
    sw      $t5,MBC_OPEN($a0)
    sw      $t6,MBC_CLOSE($a0)
    sw      $v0,MBC_VALUE($a0)
    sw      $t0,MBC_WITNESS_LO($a0)
    sw      $t9,MBC_WITNESS_HI($a0)
    sw      $v1,MBC_WITNESS_VALUE($a0)
    sw      $t7,MBC_CAUSE_BEFORE($a0)
    jr      $ra
     sw     $t8,MBC_CAUSE_AFTER($a0)
    .balign 32
    /* Match quiet and live SP-local probes to an observed RI BANK rise.
       Do not sample RI again until the transfer has retired. */
    .globl accu_mbc_anchored
accu_mbc_anchored:
    addiu   $t0,$a1,accu_mbc_image_end-accu_mbc_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sru_refresh_poll
    sw      $v0,0($a3)
    sw      $t7,4($a3)
    addu    $a2,$a2,$t7
7:  mfc0    $t0,$9
    subu    $t0,$t0,$a2
    bltz    $t0,7b
     nop
    b       .Lmbc_setup
     nop
    .balign 32
accu_mbc_image_end:
#include "mmio_pif_sp_program.inc"
#include "mmio_sp_train_program.inc"
    .set pop
