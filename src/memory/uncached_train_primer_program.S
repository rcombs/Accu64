#include "uncached_train_primer_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.uncached_train_primer,"a",@progbits
    .balign 32
    .globl utp_image,utp_end,utp_short,utp_drain,utp_refresh_only,utp_addresses,utp_stores
utp_image:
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
    li      $s1,UTP_TRAIN|0x20000000
    lw      $s2,UTP_PLAN_WITNESS($a1)
    li      $s3,UTP_STORE_VALUE
    lw      $s4,UTP_PLAN_ENTRY($a1)
    lw      $s5,UTP_PLAN_LEAD($a1)
    lw      $s6,UTP_PLAN_REFRESH_ONLY($a1)
    move    $s7,$zero
    addiu   $t0,$a2,utp_end-utp_image
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop

    /* The refresh-only reference first opens the exact measured row,
       then crosses two rising BANK edges with no RDRAM traffic. */
    move    $k0,$zero
    beqz    $s6,2f
     move   $k1,$zero
    lw      $k0,0($s2)
    xor     $k0,$k0,$zero
2:  lui     $t7,0xa470
    lui     $t6,1
    ori     $t8,$zero,60000
    mfc0    $t9,$9
    lw      $a2,16($t7)
    move    $a0,$t9
3:  mfc0    $t0,$9
    lw      $a3,16($t7)
    mfc0    $a1,$9
    xor     $t1,$a2,$a3
    and     $t1,$t1,$a3
    and     $t1,$t1,$t6
    bnez    $t1,5f
     subu   $t1,$a1,$t9
4:  move    $a0,$t0
    sltu    $t1,$t1,$t8
    bnez    $t1,3b
     move   $a2,$a3
    b       6f
     move   $a3,$zero
5:  beqz    $s6,6f
     nop
    beqzl   $s7,4b
     move   $s7,$a1
6:  addu    $t8,$a1,$s5
    bnez    $s6,7f
     nop
    /* Equalize starting rows after BANK alignment. The two lines
       are outside both candidate pages and in different banks. */
    li      $t0,UTP_RESET_OTHER|0x20000000
    li      $t1,UTP_RESET_TRAIN|0x20000000
    lw      $k0,0($t0)
    lw      $k1,0($t1)
    xor     $k1,$k1,$zero
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,7b
     nop
    move    $t3,$zero
    move    $t4,$zero
    move    $v0,$zero
    jr      $s4
     mfc0   $t2,$9

utp_drain:
    .rept UTP_SLOTS
    nop
    .endr
    /* Register-only time for the store train to reach RDRAM.
       SYNC on the VR4300 is not a write-buffer wait. */
    .rept UTP_DRAIN_SLOTS
    addu    $zero,$zero,$zero
    .endr
    b       utp_addresses
     nop
utp_short:
    .rept UTP_SLOTS
    nop
    .endr
utp_addresses:
    lui     $t0,0xa022      /* Both immediate fields are set by the fixture. */
    ori     $t0,$t0,0x2900
    lui     $t1,0xa03b
    mfc0    $t3,$9
    lw      $v0,0($t0)
    xor     $v0,$v0,$zero
    mfc0    $t4,$9
utp_refresh_only:
    mfc0    $t5,$9
    lw      $v1,0($s2)
    xor     $v1,$v1,$zero
    mfc0    $t6,$9
    lw      $t0,16($t7)
    sw      $a0,UTP_EDGE($s0)
    sw      $a1,UTP_EDGE+4($s0)
    sw      $a2,UTP_RI($s0)
    sw      $a3,UTP_RI+4($s0)
    sw      $s7,UTP_PRIOR_EDGE($s0)
    sw      $t8,UTP_GATE($s0)
    sw      $t2,UTP_TRAIN_OPEN($s0)
    sw      $t3,UTP_PRIMER_OPEN($s0)
    sw      $t4,UTP_PRIMER_CLOSE($s0)
    sw      $t5,UTP_WITNESS_OPEN($s0)
    sw      $t6,UTP_WITNESS_END($s0)
    sw      $v0,UTP_PRIMER_WORD($s0)
    sw      $v1,UTP_WITNESS_WORD($s0)
    sw      $t0,UTP_FINAL_RI($s0)
    sw      $k0,UTP_RESET_WORDS($s0)
    sw      $k1,UTP_RESET_WORDS+4($s0)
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
utp_end:
utp_stores:
    .irp i,0,4,8,12,16
    sw      $s3,\i($s1)
    .endr
    .set pop

#include "uncached_train_primer_ivw_program.inc"
