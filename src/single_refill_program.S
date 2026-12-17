#include "single_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.single_refill_image,"a",@progbits
    .balign 32
    .globl sru_image, sru_body, sru_end

    .macro tags instruction,data
    li      $t3,SRU_CODE+SRU_FIRST_I_LINE
    addiu   $t4,$t3,32*SRU_I_LINES
    addiu   $t5,$a1,\instruction
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    cache   0x05,0($a0)
    nop
    nop
    mfc0    $t6,$28
    sw      $t6,\data($a1)
    .endm

sru_image:
    mfc0    $t8,$28
    mfc0    $t9,$29
    sw      $t8,SRU_SAVED_TAG($a1)
    sw      $t9,SRU_SAVED_TAG+4($a1)
    li      $t3,SRU_CODE
    addiu   $t4,$t3,SRU_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    lui     $t3,0xa470
    lw      $t4,16($t3)
    sw      $t4,SRU_RI($a1)
    /* A read makes the target resident and clean. The cold arm performs
       Hit Invalidate only on that line. The warm arm leaves it resident. */
    lw      $t3,0($a0)
    beqz    $a2,2f
     nop
    cache   0x11,0($a0)
2:  sync
    tags    SRU_IPRE,SRU_DPRE
    /* RI_REFRESH bank 0 -> 1. Keep the last zero's opening and the
       first one's close in registers through the scored window. */
    lui     $t9,0xa470
    lui     $t3,1
    ori     $t2,$zero,2048
    move    $v0,$zero
    move    $v1,$zero
3:  mfc0    $t6,$9
    lw      $t4,16($t9)
    and     $t4,$t4,$t3
    mfc0    $t7,$9
    bnez    $t4,4f
     addiu  $t2,$t2,-1
    move    $v0,$t6
    ori     $v1,$zero,1
    b       5f
     nop
4:  bnez    $v1,6f
     nop
5:  bnez    $t2,3b
     nop
    move    $v0,$t7
    move    $v1,$zero
6:  move    $a2,$t7
    /* Give every visit the same last deliberate RDRAM address. This
       uncached read leaves the prepared D-cache tag intact. */
    lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $t8,0($t3)
    mfc0    $t6,$9
7:  subu    $t6,$t6,$a2
    sltiu   $t6,$t6,SRU_EDGE_AGE
    bnez    $t6,7b
     mfc0   $t6,$9
    move    $t9,$a2
    li      $t0,SRU_POISON
    li      $t1,SRU_WORD
    move    $t2,$t0
    mtc1    $t0,$f4
    mtc1    $t0,$f6
    mtc1    $t1,$f12
    li      $t3,SRU_LEFT
    li      $t4,SRU_RIGHT
    li      $t5,SRU_PRODUCT
    mtc1    $t3,$f8
    mtc1    $t4,$f10
    mtc1    $t5,$f14
    ctc1    $zero,$31
    li      $a2,SRU_CODE+SRU_OPEN_OFF
    li      $t3,SRU_CODE
    addiu   $t3,$t3,.Lphase-sru_image
    /* The entry used by ZSU1 and CMR1 supplies either Count half at
       the same opening PC. All data-cache prep has already finished. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    subu    $t6,$t7,$t6
    addiu   $t6,$t6,-1
    andi    $t6,$t6,1
    xor     $t6,$t6,$a3
    sll     $t6,$t6,2
    addu    $t6,$t6,$t3
    nop
    jr      $t6
     nop
.Lphase:
    nop
    jr      $a2
     nop

    .org sru_image + SRU_OPEN_OFF
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
sru_body:
    .rept SRU_SLOTS
    nop
    .endr
    .if (. - sru_body) != SRU_SLOTS*4
    .error "single-refill body slot count changed"
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    /* These endpoint stamps must precede any packet or RI access. */
    mfc0    $a3,$9
    sync
    mfc0    $a2,$9
    sw      $t3,SRU_STAMP+0($a1)
    sw      $t4,SRU_STAMP+4($a1)
    sw      $t5,SRU_STAMP+8($a1)
    sw      $t6,SRU_STAMP+12($a1)
    sw      $t7,SRU_STAMP+16($a1)
    sw      $a3,SRU_STAMP+20($a1)
    sw      $a2,SRU_ORDERED($a1)
    sw      $v0,SRU_EDGE($a1)
    sw      $t9,SRU_EDGE+4($a1)
    sw      $t8,SRU_PRIME($a1)
    sw      $v1,SRU_ANCHORED($a1)
    lui     $t3,0xa470
    lw      $t4,16($t3)
    sw      $t0,SRU_GPR+0($a1)
    sw      $t1,SRU_GPR+4($a1)
    sw      $t2,SRU_GPR+8($a1)
    sw      $t4,SRU_RI+4($a1)
    swc1    $f4,SRU_FPR+0($a1)
    swc1    $f6,SRU_FPR+4($a1)
    swc1    $f8,SRU_FPR+8($a1)
    swc1    $f10,SRU_FPR+12($a1)
    swc1    $f12,SRU_FPR+16($a1)
    cfc1    $t3,$31
    nop
    nop
    sw      $t3,SRU_FCSR($a1)
    tags    SRU_IPOST,SRU_DPOST
    lw      $t8,SRU_SAVED_TAG($a1)
    lw      $t9,SRU_SAVED_TAG+4($a1)
    mtc0    $t8,$28
    mtc0    $t9,$29
    nop
    jr      $ra
     nop
    .org sru_image + SRU_CODE_BYTES
sru_end:
    .set pop
