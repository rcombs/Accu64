#include "icache_redirect_collision_layout.h"
#include "sp_cpu_issuer_body.inc"

    .set noreorder
    .set nomacro
    .section .rodata.icache_redirect_programs,"a",@progbits

    body icache_collision_body,COLLISION_STEPS,0

    /* Each visited line witnesses one real helper fetch. */
    .macro mark_line
    addiu $v1,$v1,1
    .rept 7
    nop
    .endr
    .endm

    .balign COLLISION_LINE_BYTES
    .globl icache_collision_helper
icache_collision_helper:
    mark_line
    mark_line
    addiu $v1,$v1,1
    nop
    b     1f
     nop
    .org icache_collision_helper + 0xe0
1:
    .rept 4
    mark_line
    .endr
    addiu $v1,$v1,1
    .rept 5
    nop
    .endr
    .org icache_collision_helper + COLLISION_RETURN_WORD
    jr    $ra
     nop
    .org icache_collision_helper + COLLISION_HELPER_BYTES

    /* The two preload loops and the entire return path fit outside the
       target and helper indices. Only the deliberately chosen helper may
       evict lines from the target before its timed call. */
    .macro warm_body
    or    $t0,$t9,$zero
    addiu $t1,$t9,COLLISION_BODY_BYTES
1:  cache 0x14,0($t0)
    addiu $t0,$t0,COLLISION_LINE_BYTES
    sltu  $t2,$t0,$t1
    bne   $t2,$zero,1b
     nop
    sync
    .endm

    .balign COLLISION_LINE_BYTES
    .globl icache_collision_runner
icache_collision_runner:
    or    $t4,$ra,$zero
    or    $t9,$a0,$zero
    or    $t8,$a1,$zero
    warm_body
    jalr  $t8
     or   $v1,$zero,$zero
    beq   $a2,$zero,2f
     nop
    warm_body
2:  or    $a0,$zero,$zero
    lui   $a1,0xa400
    ori   $a1,$a1,0xa00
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
    jr    $t4
     sw   $v1,16($a3)
    /* Reserve a disjoint line even for lookahead past the wrapper. */
    .org icache_collision_runner + COLLISION_RUNNER_BYTES - COLLISION_LINE_BYTES
    .org icache_collision_runner + COLLISION_RUNNER_BYTES
