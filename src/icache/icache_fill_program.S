#include "icache_fill_layout.h"

    .set noreorder
    .section .rodata.icache_fill_image,"a",@progbits
    .balign ICF_LINE_BYTES
    .globl icache_fill_program,icache_fill_program_end
icache_fill_program:
.Lbody:
    mfc0    $v0,$9
1:  cache   0x14,0($a0)  /* Replaced with a NOP for the paired control. */
    addiu   $a1,$a1,-1
    bnez    $a1,1b
     addu   $a0,$a0,$a2
    mfc0    $v1,$9
    jr      $ra
     nop
    .if . - icache_fill_program != ICF_LINE_BYTES
    .error "Fill I timing body must occupy one cache line"
    .endif

    .org icache_fill_program + ICF_LAUNCH,0
    /* Let setup traffic settle with no further fetches or data accesses. */
    addiu   $t0,$zero,128
2:  addiu   $t0,$t0,-1
    bnez    $t0,2b
     nop
    jr      $t9
     nop

    .org icache_fill_program + ICF_RUNWAY,0
    .rept ICF_PHASES - 1
    nop
    .endr
    b       .Lbody
     nop

    .org icache_fill_program + ICF_WRAPPER,0
    /* This wrapper, including the return from the measured line and the tag
       probes, executes from KSEG1. It cannot replace any preloaded I tags. */
    addiu   $sp,$sp,-48
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    li      $s3,ICF_TARGET
    lw      $t4,ICF_PREPARE($s0)   /* 0 = invalid, 1 = old target, 2 = alias. */
    srl     $t0,$t4,1
    sll     $t0,$t0,14
    addu    $t0,$s3,$t0
    addiu   $t1,$t0,ICF_LINE_BYTES * ICF_LINES
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,ICF_LINE_BYTES
    bne     $t0,$t1,3b
     nop
    bnez    $t4,5f
     move   $t0,$s3
    addiu   $t1,$t0,ICF_LINE_BYTES * ICF_LINES
4:  cache   0x00,0($t0)
    addiu   $t0,$t0,ICF_LINE_BYTES
    bne     $t0,$t1,4b
     nop
5:
    /* Change backing after the old instructions have reached I-cache. */
    li      $t0,ICF_TARGET | 0x20000000
    addiu   $t1,$t0,ICF_LINE_BYTES * ICF_LINES
    li      $t2,ICF_NEW_INSN
6:  sw      $t2,4($t0)
    addiu   $t0,$t0,ICF_LINE_BYTES
    bne     $t0,$t1,6b
     addiu  $t2,$t2,1
    sync
    li      $t0,ICF_CODE
    cache   0x14,0($t0)
    cache   0x14,ICF_LAUNCH($t0)
    cache   0x14,ICF_RUNWAY($t0)
    bal     .Ltags
     addiu  $a0,$s0,ICF_BEFORE

    lw      $t0,ICF_PHASE($s0)
    sll     $t0,$t0,2
    li      $t9,ICF_CODE + ICF_RUNWAY + (ICF_PHASES - 1) * 4
    subu    $t9,$t9,$t0
    li      $t0,ICF_CODE + ICF_LAUNCH
    move    $a0,$s3
    move    $a1,$s1
    move    $a2,$s2
    mfc0    $s4,$9
    jalr    $t0
     nop
    sw      $v0,ICF_START($s0)
    sw      $v1,ICF_END($s0)
    sw      $a0,ICF_CURSOR($s0)
    sw      $s4,ICF_LAUNCH_COUNT($s0)
    bal     .Ltags
     addiu  $a0,$s0,ICF_AFTER

    /* Fetch each entry only after all post-operation tags are captured. */
    addiu   $s2,$s3,ICF_LINE_BYTES * ICF_LINES
    addiu   $s1,$s0,ICF_VALUES
7:  jalr    $s3
     nop
    sw      $v0,0($s1)
    addiu   $s3,$s3,ICF_LINE_BYTES
    bne     $s3,$s2,7b
     addiu  $s1,$s1,4
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    jr      $ra
     addiu  $sp,$sp,48

.Ltags:
    li      $t0,ICF_CODE
    cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,0($a0)
    move    $t0,$s3
    addiu   $t2,$t0,ICF_LINE_BYTES * ICF_LINES
8:  cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    addiu   $t0,$t0,ICF_LINE_BYTES
    addiu   $a0,$a0,4
    bne     $t0,$t2,8b
     sw     $t1,0($a0)
    jr      $ra
     nop
    .org icache_fill_program + ICF_CODE_BYTES,0
icache_fill_program_end:

#include "cpu/count_warm_redirect_program.inc"
