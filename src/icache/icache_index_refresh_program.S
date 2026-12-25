#include "icache_index_refresh_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.icache_index_refresh,"a",@progbits
    .balign 32
    .globl ire_image, ire_launch, ire_close, ire_tail

    .macro ire_record offset
    sw      $t0,\offset($s0)
    sw      $t1,\offset+4($s0)
    sw      $t2,\offset+8($s0)
    .endm

    .macro ire_tag dest,base
    cache   0x04,0(\base)
    nop
    nop
    mfc0    \dest,$28
    nop
    .endm

ire_image:
    sd      $ra,IRE_SAVED($a0)
    sd      $s0,IRE_SAVED+8($a0)
    sd      $s1,IRE_SAVED+16($a0)
    sd      $s2,IRE_SAVED+24($a0)
    sd      $s3,IRE_SAVED+32($a0)
    sd      $s4,IRE_SAVED+40($a0)
    sd      $s5,IRE_SAVED+48($a0)
    sd      $s6,IRE_SAVED+56($a0)
    sd      $s7,IRE_SAVED+64($a0)
    move    $s0,$a0
    lui     $s1,0xa470
    li      $s3,IC_INDEX_CODE
    lui     $s4,(IRE_RUN >> 16)
    ori     $s4,$s4,%lo(IRE_RUN + (ire_close - ire_image))
    lw      $s5,IRE_OPERAND($s0)
    move    $s6,$s5
    lw      $s7,IRE_ENTRY($s0)
    lw      $a0,IRE_ORIGIN($s0)
    lw      $a3,IRE_PHASE($s0)
    li      $t0,IRE_RUN
    addiu   $t1,$t0,IRE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,0($s3)
    li      $a1,IC_INDEX_TARGET + IC_INDEX_LINE
    cache   0x14,0($a1)
    sync
    ire_tag $t0,$s3
    ire_tag $t1,$a1
    sw      $t0,IRE_BEFORE($s0)
    sw      $t1,IRE_BEFORE+4($s0)

    /* Anchor to the upcoming RI edge as in RCD1. The final prior
       edge has the selected polarity. Refresh remains enabled. */
    mfc0    $k0,$9
    lw      $k1,16($s1)
    bal     .Ledge
     nop
    lw      $v0,IRE_BANK($s0)
    lui     $v1,1
    and     $t3,$t1,$v1
    beq     $t3,$v0,2f
     nop
    bal     .Ledge
     nop
2:  ire_record IRE_PRE
    bal     .Ledge
     nop
    ire_record IRE_PRE+12
    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $s2,$t0,$t2
    addiu   $s2,$s2,RCS_PERIOD
    sw      $s2,IRE_EDGE($s0)
    lw      $t0,IRE_OFFSET($s0)
    addu    $t0,$t0,$s2
    addiu   $t0,$t0,-32

    /* The last memory access before launch opens the body page.
       The alias tail uses the original MFC0, argument moves, and
       JALR sequence to enter the warmed one-line #1524 body. */
    lui     $t1,%hi(IC_INDEX_CODE | 0x20000000)
    lw      $zero,%lo(IC_INDEX_CODE)($t1)
3:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,3b
     nop
    lui     $t9,(IRE_RUN >> 16)
    ori     $t9,$t9,%lo(IRE_RUN + (.Lpad - ire_image) + 20)
    accu_count_phase_jump $a0
.Lpad:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $t4,$9
ire_launch:
    jr      $s7
     nop

    .balign 32
ire_tail:
    mfc0    $t8,$9
    move    $a0,$s5
    jalr    $s3
     move   $a1,$s6
    jr      $s4
     nop
ire_close:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9

    sw      $t2,IRE_STAMP($s0)
    sw      $t3,IRE_STAMP+4($s0)
    sw      $t4,IRE_STAMP+8($s0)
    sw      $t5,IRE_STAMP+12($s0)
    sw      $t6,IRE_STAMP+16($s0)
    sw      $t7,IRE_STAMP+20($s0)
    sw      $t8,IRE_TAIL_COUNT($s0)
    sw      $v0,IRE_BODY_COUNT($s0)
    sw      $v1,IRE_BODY_COUNT+4($s0)
    sw      $a0,IRE_CURSOR($s0)
    ire_tag $t0,$s3
    li      $a1,IC_INDEX_TARGET + IC_INDEX_LINE
    ire_tag $t1,$a1
    sw      $t0,IRE_AFTER($s0)
    sw      $t1,IRE_AFTER+4($s0)

    addiu   $t0,$s2,IRE_CONFIRM_AGE
4:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,4b
     nop
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    ire_record IRE_CONFIRM
    move    $k0,$t0
    move    $k1,$t1
    bal     .Ledge
     nop
    ire_record IRE_FOLLOW
    ori     $t0,$zero,1
    sw      $t0,IRE_DONE($s0)
.Lreturn:
    ld      $ra,IRE_SAVED($s0)
    ld      $s1,IRE_SAVED+16($s0)
    ld      $s2,IRE_SAVED+24($s0)
    ld      $s3,IRE_SAVED+32($s0)
    ld      $s4,IRE_SAVED+40($s0)
    ld      $s5,IRE_SAVED+48($s0)
    ld      $s6,IRE_SAVED+56($s0)
    ld      $s7,IRE_SAVED+64($s0)
    jr      $ra
     ld     $s0,IRE_SAVED+8($s0)

    /* Read-only edge bracket from the last old read's opening
       to the first changed read's close. No RI polls overlap the
       launch or restart interval. */
.Ledge:
    mfc0    $v1,$9
    addiu   $v1,$v1,12000
5:  mfc0    $t3,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    xor     $t7,$t1,$k1
    sll     $t7,$t7,15
    bltz    $t7,6f
     move   $t0,$k0
    move    $k0,$t3
    subu    $t7,$t2,$v1
    bltz    $t7,5b
     move   $k1,$t1
    b       .Lreturn
     nop
6:  move    $k0,$t3
    jr      $ra
     move   $k1,$t1
    .org ire_image + IRE_BYTES
    .set pop
