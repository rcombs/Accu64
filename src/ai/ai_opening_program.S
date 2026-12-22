#include "ai_opening_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.122.ai_opening_program,"a",@progbits
    .balign 32
    .globl aoc_image, aoc_end, aoc_pad, aoc_after, aoc_load, aoc_sham, aoc_offer
aoc_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    lui     $s1,0xa450
    lui     $s2,0xa470
    li      $s3,AOC_NEAR|0x20000000
    li      $s4,AOC_OTHER|0x20000000
    lw      $s5,AOC_PLAN_PROBE($a0)
    lw      $s6,AOC_PLAN_LEAD($a0)
    lw      $s7,AOC_PLAN_BYTES($a0)
    lw      $t9,AOC_PLAN_TAP($a0)
    addiu   $t0,$a1,aoc_end-aoc_image
.Lwarm:
    cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,.Lwarm
     nop

    /* Observe a rising BANK edge before staging either of the two
       open rows. All phase writes precede those last two RAM reads. */
    lui     $t7,1
    mfc0    $t0,$9
    lw      $a3,16($s2)
    addiu   $t8,$t0,24000
.Lbank:
    mfc0    $t1,$9
    lw      $v1,16($s2)
    mfc0    $v0,$9
    xor     $t2,$a3,$v1
    and     $t2,$t2,$v1
    and     $t2,$t2,$t7
    bnez    $t2,.Lbank_found
     subu   $t2,$v0,$t8
    move    $t0,$t1
    bltz    $t2,.Lbank
     move   $a3,$v1
    b       .Lexit
     nop
.Lbank_found:
    sw      $t0,AOC_EDGE($s0)
    sw      $v0,AOC_EDGE+4($s0)
    sw      $a3,AOC_RI($s0)
    sw      $v1,AOC_RI+4($s0)
    addu    $s6,$s6,$v0
    addiu   $t7,$s6,-96
.Lpre:
    mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,.Lpre
     nop
    mfc0    $a1,$9
    lw      $a3,12($s1)
    mfc0    $a2,$9
    lw      $s4,0($s4)
    lw      $s3,0($s3)
    xor     $s3,$s3,$zero
.Ldue:
    mfc0    $t8,$9
    subu    $t8,$t8,$s6
    bltz    $t8,.Ldue
     nop
aoc_offer:
    mfc0    $t0,$9
    sw      $s7,4($s1)
    mfc0    $t1,$9
aoc_pad:
    .rept AOC_PAD_WORDS
    nop
    .endr
aoc_after:
    move    $t5,$zero
    move    $t6,$zero
    beqz    $t9,.Lsave
     move   $t7,$zero
    addu    $t9,$t9,$t1
.Lcut:
    mfc0    $t8,$9
    subu    $t8,$t8,$t9
    bltz    $t8,.Lcut
     nop
    mfc0    $t5,$9
    lw      $t7,4($s1)
    mfc0    $t6,$9
.Lsave:
    lw      $v0,16($s2)
    sw      $a1,AOC_DAC($s0)
    sw      $a2,AOC_DAC+4($s0)
    sw      $a3,AOC_DAC+8($s0)
    sw      $s3,AOC_PRIMES($s0)
    sw      $s4,AOC_PRIMES+4($s0)
    sw      $t0,AOC_WRITE($s0)
    sw      $t1,AOC_WRITE+4($s0)
    sw      $t2,AOC_LOAD($s0)
    sw      $t4,AOC_LOAD+4($s0)
    sw      $t3,AOC_LOAD+8($s0)
    sw      $t5,AOC_LEN($s0)
    sw      $t6,AOC_LEN+4($s0)
    sw      $t7,AOC_LEN+8($s0)
    sw      $v0,AOC_RI_AFTER($s0)
    ori     $t0,$zero,1
    sw      $t0,AOC_DONE($s0)
.Lexit:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
aoc_end:
aoc_load:
    mfc0    $t2,$9
    lw      $t3,0($s5)
    xor     $t3,$t3,$zero
    mfc0    $t4,$9
aoc_sham:
    or      $t3,$zero,$zero
    .set pop
