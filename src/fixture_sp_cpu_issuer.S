    .set noreorder
    .set nomacro

    .macro measure_issuer
    addiu $sp,$sp,-16
    sw    $ra,12($sp)
    or    $t9,$a0,$zero
    or    $a0,$a1,$zero
    or    $a1,$a2,$zero
    mfc0  $t0,$9
    nop
    nop
    jalr  $t9
     nop
    mfc0  $t1,$9
    nop
    nop
    sync
    mfc0  $t3,$9
    nop
    nop
    sw    $t0,0($a3)
    sw    $t1,4($a3)
    sw    $t3,8($a3)
    sw    $v0,12($a3)
    lw    $ra,12($sp)
    jr    $ra
     addiu $sp,$sp,16
    .endm

    .section .text.sp_cpu_measure_issuer,"ax",@progbits
    .balign 32
    .globl sp_cpu_measure_issuer
    .ent sp_cpu_measure_issuer
sp_cpu_measure_issuer:
    measure_issuer
    .end sp_cpu_measure_issuer

    /* The installed cached body occupies offsets 0x200–0x7ff in
       its 2 KiB I-cache group. Keep the full wrapper below it. */
    .section .text.accu64.aligned_tail.sp_cpu_measure_issuer_warm,"ax",@progbits
    .balign 2048
    .globl sp_cpu_measure_issuer_warm
    .ent sp_cpu_measure_issuer_warm
sp_cpu_measure_issuer_warm:
    /* a1 is the cached body size, or zero for a KSEG1 issuer. */
    beq   $a1,$zero,2f
     or   $t0,$a0,$zero
    addu  $t1,$a0,$a1
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    sltu  $t2,$t0,$t1
    bne   $t2,$zero,1b
     nop
    sync
2:  or    $a1,$zero,$zero
    measure_issuer
    .end sp_cpu_measure_issuer_warm
    .org sp_cpu_measure_issuer_warm + 0x200

#include "sp_cpu_issuer_body.inc"

    .section .rodata.sp_cpu_issuer,"a",@progbits
    body issuer_sham_short,32,0
    body issuer_sham_long,96,0
    body issuer_load_short,32,1
    body issuer_load_long,96,1
    body issuer_store_short,32,2
    body issuer_store_long,96,2
