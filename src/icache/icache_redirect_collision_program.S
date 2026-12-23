#include "icache_redirect_collision_layout.h"
#include "icache_bank_gate.inc"
#include "sp/sp_cpu_issuer_body.inc"
#include "cpu/count_phase_gate.inc"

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
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $ra,40($sp)
    sd    $s5,48($sp)
    or    $s0,$a3,$zero
    or    $s1,$a0,$zero
    lw    $s5,COLLISION_ORIGIN($s0)
    b     .Lprefill
     lw   $a3,COLLISION_PHASE($s0)
.Lprepared:
    warm_body
    jalr  $t8
     or   $v1,$zero,$zero
    beq   $a2,$zero,2f
     nop
    warm_body
2:  b     .Lbank
     or   $a0,$zero,$zero
    .balign 32
.Lpad:
    .rept 5
    nop
    .endr
    b     .Lread_open
     nop
.Lread_open:
    mfc0  $t6,$9
    nop
    nop
    mfc0  $t7,$9
    nop
    nop
    nop
    nop
.Llaunch:
    mfc0  $t0,$9
    nop
    nop
    jalr  $s1
     nop
    mfc0  $t1,$9
    nop
    nop
    mfc0  $t2,$9
    nop
    nop
    mfc0  $t4,$9
    sync
    mfc0  $t3,$9
    nop
    nop
    sw    $t0,0($s0)
    sw    $t1,4($s0)
    sw    $t3,8($s0)
    sw    $v0,12($s0)
    sw    $v1,16($s0)
    sw    $a2,20($s0)
    sw    $t8,24($s0)
    sw    $s2,28($s0)
    sw    $t6,COLLISION_PRE($s0)
    sw    $t7,COLLISION_PRE+4($s0)
    sw    $t2,COLLISION_POST($s0)
    sw    $t4,COLLISION_POST+4($s0)
    sw    $s3,COLLISION_CHECKPOINT($s0)
    b     .Lrestore
     sw   $s4,COLLISION_CHECKPOINT+4($s0)
.Lprefill:
    or    $t9,$a0,$zero
    or    $t8,$a1,$zero
    lui   $t0,(COLLISION_RUNNER >> 16)
    ori   $t0,$t0,(COLLISION_RUNNER & 0xffff)
    addiu $t1,$t0,COLLISION_RUNNER_BYTES
1:  cache 0x14,0($t0)
    addiu $t0,$t0,COLLISION_LINE_BYTES
    bne   $t0,$t1,1b
     nop
    b     .Lprepared
     nop
.Lbank:
    /* The deliberately displaced body refills from RDRAM. Keep those
       refills past this refresh opportunity and before the next. */
    icache_bank_gate $a2,$t8,$t6,$t0,$t2,$t5,$t7,$t3,$t1,.Lbank_timeout
    or    $s2,$t6,$zero
    /* Prime the collision body page with a last, uncached read. */
    lui   $t0,0xa01a
    lw    $t0,0x200($t0)
    lui   $a1,0xa400
    ori   $a1,$a1,0xa00
    lui   $t9,((COLLISION_RUNNER+(.Lpad-icache_collision_runner)+20) >> 16)
    ori   $t9,$t9,((COLLISION_RUNNER+(.Lpad-icache_collision_runner)+20) & 0xffff)
    accu_count_phase_jump $s5
.Lbank_timeout:
    sw    $zero,16($s0)
.Lrestore:
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $ra,40($sp)
    ld    $s5,48($sp)
    jr    $ra
     addiu $sp,$sp,64
    /* Reserve a disjoint line even for lookahead past the wrapper. */
    .org icache_collision_runner + COLLISION_RUNNER_BYTES - COLLISION_LINE_BYTES
    .org icache_collision_runner + COLLISION_RUNNER_BYTES

    .globl icache_collision_checkpoint
icache_collision_checkpoint:
    mfc0  $s3,$9
    mfc0  $s4,$9
