#include "icache_index_timing_layout.h"
#include "icache_bank_gate.inc"

    .set noreorder
    .section .rodata.icache_index_timing,"a",@progbits
    .balign 32
    .globl icache_index_program,icache_index_program_end
icache_index_program:
    /* One warmed I-cache line contains the entire measured body and return.
       The caller patches only the CACHE word. The ALU control also reads a0. */
    mfc0    $v0,$9
1:  cache   0,0($a0)
    sltu    $t0,$a0,$a1
    bnez    $t0,1b
     addiu  $a0,$a0,IC_INDEX_LINE
    mfc0    $v1,$9
    jr      $ra
     nop
    .if . - icache_index_program != IC_INDEX_LINE
    .error "Indexed I-cache timing loop must occupy one line"
    .endif

    .org icache_index_program + IC_INDEX_WRAPPER,0
    /* This entire wrapper runs in KSEG1. No fetches in its entry, tag
       reads, launch aperture or return can replace the prepared tags. */
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    li      $s1,IC_INDEX_TARGET
    addiu   $s2,$s1,(IC_INDEX_LINES - 1) * IC_INDEX_LINE
    li      $s3,IC_INDEX_CODE
    move    $s4,$a2
    move    $s5,$a1
    move    $s6,$a3
    andi    $t0,$s4,IC_INDEX_CACHED
    beqz    $t0,.Linvalid
     move   $t1,$s5
.Lvalid:
    cache   0x14,0($t1)
    bne     $t1,$s2,.Lvalid
     addiu  $t1,$t1,IC_INDEX_LINE
    b       .Lprepared
     nop
.Linvalid:
    cache   0,0($t1)
    bne     $t1,$s2,.Linvalid
     addiu  $t1,$t1,IC_INDEX_LINE
.Lprepared:
    cache   0x14,0($s3)
    bal     .Ltags
     addiu  $a0,$s0,IC_INDEX_TAGS_BEFORE
    sync
    andi    $t1,$s4,IC_INDEX_VI_CLOSED
    mfc0    $t7,$9
    beqz    $t1,.Lbank
     move   $t8,$t7

    lui     $t3,0xa440
    li      $t4,IC_INDEX_WAIT_COUNT
    move    $t5,$t7
    addiu   $t2,$zero,IC_INDEX_ANCHOR_LINE - 2
    addiu   $t9,$zero,IC_INDEX_ANCHOR_LINE
.Lbeam:
    mfc0    $t1,$9
    lw      $t6,16($t3)
    mfc0    $t8,$9
    andi    $t0,$t6,0x03fe
    bne     $t0,$t2,.Ldeadline
     subu   $t0,$t8,$t5
    beq     $t2,$t9,.Llaunch_tap
     move   $t2,$t9
.Ldeadline:
    sltu    $t0,$t0,$t4
    bnez    $t0,.Lbeam
     move   $t7,$t1
    addiu   $t0,$zero,1
    sw      $t0,IC_INDEX_TIMEOUT($s0)
    b       .Lreturn
     nop
    nop
.Llaunch_tap:
    move    $a0,$s5
    jalr    $s3
     move   $a1,$s6
    sw      $v0,IC_INDEX_START($s0)
    sw      $v1,IC_INDEX_END($s0)
    sw      $t6,IC_INDEX_BEAM($s0)
    sw      $t7,IC_INDEX_ANCHOR_LO($s0)
    sw      $t8,IC_INDEX_ANCHOR_HI($s0)
    sw      $a0,IC_INDEX_CURSOR($s0)
    bal     .Ltags
     addiu  $a0,$s0,IC_INDEX_TAGS_AFTER
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     addiu  $sp,$sp,80

.Lbank:
    /* The first self-invalidate refills the executing line. Open that
       refill well clear of a refresh edge while VI is stopped. */
    icache_bank_gate $t7,$t8,$t6,$t3,$t2,$t0,$t9,$t1,$t5,.Lbank_timeout
    b       .Llaunch_tap
     nop
.Lbank_timeout:
    addiu   $t0,$zero,1
    b       .Lreturn
     sw     $t0,IC_INDEX_TIMEOUT($s0)

.Ltags:
    move    $t0,$s1
2:  cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $v0,$28
    addiu   $t0,$t0,IC_INDEX_LINE
    sw      $v0,0($a0)
    sltu    $t1,$s2,$t0
    beqz    $t1,2b
     addiu  $a0,$a0,4
    jr      $ra
     nop
icache_index_program_end:
