#include "pi_refresh_drain_layout.h"

/* RI_REFRESH.BANK is bit 16 (N64 SDK rcp.h). A transition lies between
 * the starts of the last old sample and the end of the first new one.
 * a3 is the initial raw RI word sampled from t8; t4/t5 yield the
 * bracket, t6 the changed word, and t8 the opening of that read. */
    .macro prd_edge exit=.Lprd_exit, pad=0
    move  $t4,$t8
    addiu $t7,$t4,8*PRD_BANK_COUNT
.Lprd_edge\@:
    mfc0  $t8,$9
    lw    $t6,0x10($s1)
    mfc0  $t5,$9
    xor   $t0,$a3,$t6
    and   $t0,$t0,$s5
    bnez  $t0,.Lprd_found\@
     subu $t0,$t5,$t7
    .rept \pad
    nop
    .endr
    bltz  $t0,.Lprd_edge\@
     move $t4,$t8
    b     \exit
     nop
.Lprd_found\@:
    .endm

    .section .rodata.pi_refresh_drain,"a",@progbits
    .balign 32
    .globl prd_image, prd_image_end, prd_offer, prd_poll, prd_read
prd_image:
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    move  $s0,$a0
    move  $t0,$a1
    addiu $t1,$a1,PRD_CODE_BYTES
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    lw    $s2,PRD_LEAD($s0)
    lw    $s3,PRD_LENGTH($s0)
    lw    $s4,PRD_TAP_ADDR($s0)
    lw    $s6,PRD_TAP_AGE($s0)
    lw    $s7,PRD_BANK($s0)
    lui   $s1,0xa470
    lui   $s5,1
    lui   $v1,0xa460
    lui   $a0,0xa430
    addiu $a0,$a0,8
    mfc0  $t8,$9
    lw    $a3,0x10($s1)
    /* Start with the requested polarity so the first observed edge
       leads to the opposite bank, and the second is the launch anchor. */
    and   $t0,$a3,$s5
    beq   $t0,$s7,2f
     nop
    prd_edge
    move  $a3,$t6
2:  prd_edge
    sw    $t4,PRD_PRIOR($s0)
    sw    $t5,PRD_PRIOR+4($s0)
    sw    $t6,PRD_PRIOR+8($s0)
    move  $a3,$t6
    prd_edge
    move  $s5,$t4
    move  $s7,$t5
    move  $a3,$t6
    addu  $s2,$s2,$s7
3:  mfc0  $t0,$9
    subu  $t0,$t0,$s2
    bltz  $t0,3b
     nop
    /* VR4300 User's Manual §6.3.3: Count advances at half the CPU rate. */
    mfc0  $t4,$9
    mfc0  $t5,$9
    mfc0  $a1,$9
prd_offer:
    sw    $s3,12($v1)
    sync
    mfc0  $s2,$9
    beqz  $s4,prd_poll
     addiu $a2,$a1,4095

    /* Extra RAM traffic is isolated in a separate visitor. Keep the
       tap stamps and data in registers until the first positive MI. */
    addu  $s6,$s2,$s6
4:  mfc0  $t0,$9
    subu  $t0,$t0,$s6
    bltz  $t0,4b
     nop
    mfc0  $t8,$9
prd_read:
    lw    $s4,0($s4)
    xor   $s4,$s4,$zero
    mfc0  $s6,$9

    .balign 32
    pi_raw_poll prd_poll
    sw    $s5,PRD_ANCHOR($s0)
    sw    $s7,PRD_ANCHOR+4($s0)
    sw    $a3,PRD_ANCHOR+8($s0)
    sw    $t4,PRD_PHASE($s0)
    sw    $t5,PRD_PHASE+4($s0)
    addiu $t1,$a2,-4095
    sw    $t1,PRD_PHASE+8($s0)
    sw    $s2,PRD_OFFER_CLOSE($s0)
    sw    $a1,PRD_IRQ($s0)
    sw    $t2,PRD_IRQ+4($s0)
    sw    $v0,PRD_IRQ+8($s0)
    lw    $t0,PRD_TAP_ADDR($s0)
    beqz  $t0,5f
     lui  $s5,1
    sw    $t8,PRD_TAP($s0)
    sw    $s6,PRD_TAP+4($s0)
    sw    $s4,PRD_TAP+8($s0)
5:  mfc0  $t4,$9
    lw    $a3,0x10($s1)
    mfc0  $t5,$9
    sw    $t4,PRD_POST($s0)
    sw    $t5,PRD_POST+4($s0)
    sw    $a3,PRD_POST+8($s0)
    move  $t8,$t4
    prd_edge
    sw    $t4,PRD_FOLLOW($s0)
    sw    $t5,PRD_FOLLOW+4($s0)
    sw    $t6,PRD_FOLLOW+8($s0)
    ori   $t0,$zero,1
    sw    $t0,PRD_DONE($s0)
.Lprd_exit:
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $ra
     addiu $sp,$sp,64
    .org prd_image + PRD_CODE_BYTES
prd_image_end:
