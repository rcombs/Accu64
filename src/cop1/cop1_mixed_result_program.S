#include "cop1_mixed_result_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cop1_mixed_result_image,"a",@progbits
    .balign 32
    .globl cmr_image, cmr_body, cmr_end

    .macro tags icache,dcache
    li      $t0,CMR_CODE+CMR_FIRST_LINE
    addiu   $t1,$t0,32*CMR_I_LINES
    addiu   $t2,$a0,\icache
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)
    cache   0x05,CMR_STORE($a0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\dcache($a0)
    .endm

cmr_image:
    mfc0    $t8,$28
    mfc0    $t9,$29
    li      $t0,CMR_CODE
    addiu   $t1,$t0,CMR_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    ldc1    $f8,CMR_INPUTS+0($a0)
    ldc1    $f10,CMR_INPUTS+8($a0)
    ldc1    $f12,CMR_INPUTS+16($a0)
    ldc1    $f14,CMR_INPUTS+24($a0)
    lui     $t0,%hi(CMR_POISON_HI)
    li      $t1,CMR_POISON_LO
    dsll32  $t0,$t0,0
    or      $t0,$t0,$t1
    dmtc1   $t0,$f4
    dmtc1   $t0,$f6
    sd      $t0,CMR_STORE($a0)
    move    $t7,$t1
    lw      $t6,CMR_COUNT($a0)
    lw      $t0,CMR_INITIAL($a0)
    move    $v0,$zero
    move    $v1,$zero
    ctc1    $t0,$31
    sync
    tags    CMR_IPRE,CMR_DPRE
    move    $a1,$a0               /* GPR 4 and GPR 5 hold identical data */
    li      $a2,CMR_CODE+CMR_OPEN_OFF
    li      $t3,CMR_CODE
    addiu   $t3,$t3,.Lphase-cmr_image
    /* Replicate ZSU1's opening half selection before the fixed triplet. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    subu    $t2,$t1,$t0
    addiu   $t2,$t2,-1
    andi    $t2,$t2,1
    xor     $t2,$t2,$a3
    sll     $t2,$t2,2
    addu    $t2,$t2,$t3
    nop
    jr      $t2
     nop
.Lphase:
    nop
    jr      $a2
     nop

    .org cmr_image + CMR_OPEN_OFF
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    nop
cmr_body:
    /* Five patched slots. For the BC1 arms the common branch uses slot 2,
       its delay witness is slot 3, and a taken branch skips slot 4. */
    .rept 5
    nop
    .endr
    addiu   $t6,$t6,-1
    bnez    $t6,cmr_body
     nop
    .if (. - cmr_body) != CMR_SLOTS*4
    .error "COP1 mixed pair slot count changed"
    .endif

    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sync
    mfc0    $t6,$9
    sw      $t0,CMR_STAMPS+0($a0)
    sw      $t1,CMR_STAMPS+4($a0)
    sw      $t2,CMR_STAMPS+8($a0)
    sw      $t3,CMR_STAMPS+12($a0)
    sw      $t4,CMR_STAMPS+16($a0)
    sw      $t5,CMR_STAMPS+20($a0)
    sw      $t6,CMR_DRAIN($a0)
    cfc1    $t0,$31
    sw      $t7,CMR_GPR($a0)
    sw      $v0,CMR_DELAY($a0)
    sw      $v1,CMR_FALL($a0)
    sw      $t0,CMR_FCSR($a0)
    sdc1    $f4,CMR_OUTPUTS+0($a0)
    sdc1    $f6,CMR_OUTPUTS+8($a0)
    sdc1    $f8,CMR_OUTPUTS+16($a0)
    sdc1    $f10,CMR_OUTPUTS+24($a0)
    sdc1    $f12,CMR_OUTPUTS+32($a0)
    sdc1    $f14,CMR_OUTPUTS+40($a0)
    tags    CMR_IPOST,CMR_DPOST
    mtc0    $t8,$28
    mtc0    $t9,$29
    nop
    jr      $ra
     nop
    .org cmr_image + CMR_CODE_BYTES
cmr_end:
    .set pop
