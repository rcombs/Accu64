#include "sp_store_burst_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.sp_store_burst,"a",@progbits

    .macro open_count
    mfc0  $t0,$9
    nop
    nop
    nop
    nop
    mfc0  $t1,$9
    .endm

    .macro store_loop store
1:  addiu $a3,$a3,-1
    .globl \store
\store:
    sw    $v1,0($t5)
    bnez  $a3,1b
     addu $t5,$t5,$t8
    .endm

    .balign 32
    .globl accu_sp_store_burst_image
accu_sp_store_burst_image:
    /* a0: plan, a1: output, a2: installed entry. Stay in this image
       from prefill through the return, including the branch delay slots. */
    addiu $t0,$a2,ACCU_SP_STORE_BURST_CODE_BYTES
1:  cache 0x14,0($a2)
    addiu $a2,$a2,32
    bne   $a2,$t0,1b
     nop
    sync
    lw    $t5,0($a0)
    lw    $a3,4($a0)
    lw    $t8,8($a0)
    lw    $t9,12($a0)
    move  $v0,$zero
    lui   $v1,ACCU_SP_STORE_BURST_WORD >> 16
    ori   $v1,$v1,ACCU_SP_STORE_BURST_WORD & 0xffff
    move  $t4,$zero
    move  $t6,$zero
    bnez  $t9,.Lgap
     lw   $t9,16($a0)

    .balign 32
    open_count
    store_loop accu_sp_store_burst_dense_sw
.Lclose:
    mfc0  $t2,$9
    .globl accu_sp_store_burst_lw
accu_sp_store_burst_lw:
    lw    $v0,0($t9)
    xor   $v0,$v0,$zero
    mfc0  $t3,$9
    nop
    nop
    sync
    mfc0  $t7,$9
    mfc0  $t8,$9
    sw    $t0,0($a1)
    sw    $t1,4($a1)
    sw    $t2,8($a1)
    sw    $t3,12($a1)
    sw    $t7,16($a1)
    sw    $t8,20($a1)
    sw    $t4,24($a1)
    sw    $t6,28($a1)
    jr    $ra
     sw   $v0,32($a1)

    .balign 32
.Lgap:
    open_count
    store_loop accu_sp_store_burst_prefix_sw
    mfc0  $t4,$9
    .globl accu_sp_store_burst_jump
accu_sp_store_burst_jump:
    b     accu_sp_store_burst_gap_end
     nop
    .rept ACCU_SP_STORE_BURST_MAX_GAP
    nop
    .endr
    .globl accu_sp_store_burst_gap_end
accu_sp_store_burst_gap_end:
    mfc0  $t6,$9
    .globl accu_sp_store_burst_last_sw
accu_sp_store_burst_last_sw:
    sw    $v1,0($t5)
    b     .Lclose
     nop

    .org accu_sp_store_burst_image + ACCU_SP_STORE_BURST_CODE_BYTES
