#include "ri_clean_refill_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_clean_refill,"a",@progbits
    .balign 32
    .globl cfr_image,cfr_stream,cfr_first_gap,cfr_second_gap,cfr_observe_first,cfr_observe_second,cfr_observe_end
cfr_image:
    /* The live record and the saved frame are uncached. There is no
       stack, trace or tag access from the final row primer to close. */
    sd      $ra,CFR_SAVED+0($a0)
    sd      $s0,CFR_SAVED+8($a0)
    sd      $s1,CFR_SAVED+16($a0)
    sd      $s2,CFR_SAVED+24($a0)
    sd      $s3,CFR_SAVED+32($a0)
    sd      $s4,CFR_SAVED+40($a0)
    sd      $s5,CFR_SAVED+48($a0)
    sd      $s6,CFR_SAVED+56($a0)
    sd      $s7,CFR_SAVED+64($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,CFR_SAVED+72($a0)
    sw      $t1,CFR_SAVED+76($a0)
    move    $s0,$a0
    lw      $s1,CFR_DATA($s0)
    lw      $s2,CFR_END($s0)
    lw      $s3,CFR_ORIGIN($s0)
    lw      $s4,CFR_PHASE($s0)
    lw      $a0,CFR_WARM($s0)
    li      $t3,0x0fffffc0
    move    $t4,$zero
    move    $t0,$s1
1:  cache   0x01,0($t0)           /* Write back any old owner before invalidating. */
    beqz    $a0,2f
     nop
    lw      $zero,0($t0)          /* Allocate without making a dirty victim. */
2:  cache   0x05,0($t0)
    nop
    mfc0    $t1,$28
    bnez    $a0,3f
     and    $t1,$t1,$t3
    b       4f
     andi   $t2,$t1,0xc0
3:  sll     $t2,$t0,3
    srl     $t2,$t2,15
    sll     $t2,$t2,8
    ori     $t2,$t2,0xc0
    xor     $t2,$t2,$t1
4:  sltu    $t2,$zero,$t2
    addu    $t4,$t4,$t2
    addiu   $t0,$t0,16
    bne     $t0,$s2,1b
     nop
    sw      $t1,CFR_BEFORE_TAG($s0)
    sw      $t4,CFR_BEFORE_ERRORS($s0)

    li      $t0,CFR_CODE
    addiu   $t1,$t0,CFR_CODE_BYTES
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop
    sync
    li      $a2,0xa4700010
    mfc0    $k0,$9
    lw      $k1,0($a2)
    lw      $a0,CFR_BANK($s0)
    addiu   $v0,$s0,CFR_PRE
6:  bal     .Lcfr_edge
     nop
    srl     $t0,$k1,16
    andi    $t0,$t0,1
    bne     $t0,$a0,6b
     nop
    bal     .Lcfr_edge
     addiu  $v0,$v0,12
    bal     .Lcfr_edge
     addiu  $v0,$v0,12
    lw      $t0,CFR_LEAD($s0)
    addu    $s5,$t0,$t2           /* Last BANK midpoint plus requested lead. */
    subu    $t7,$s5,$s3
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    srl     $t3,$s4,1
    addiu   $t3,$t3,3
    subu    $t7,$t3,$t7
    reduce  3
    addu    $s5,$s5,$t7
    sw      $s5,CFR_GOAL($s0)

    /* Set the other bank rows consistently before opening the target
       row. The scrub and all reads of the live record precede the prime. */
    li      $t0,0xa0004000
    li      $t1,0xa0804000
    lui     $t2,0x0010
7:  lw      $zero,0($t0)
    lw      $zero,0x800($t0)
    addu    $t0,$t0,$t2
    bne     $t0,$t1,7b
     nop
    addiu   $t2,$s5,-CFR_PRIME_LEAD
8:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,8b
     nop
    li      $t0,CFR_PRIMER
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
    mfc0    $s7,$9
    addiu   $a0,$s5,-7
    move    $a3,$s4
    move    $k1,$zero
    lui     $t9,CFR_CODE>>16
    ori     $t9,$t9,(CFR_CODE&0xffff)+(.Lcfr_gate-cfr_image)+20
    accu_count_phase_jump $s3
.Lcfr_gate:
    .space 20,0
    b       .Lcfr_wait
     move   $v1,$zero
.Lcfr_wait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$a0
    nop
    bltz    $v0,.Lcfr_wait
     nop
    mfc0    $t0,$9
    move    $s3,$zero
    move    $s4,$zero
    mfc0    $t1,$9
    move    $s5,$zero
    move    $k0,$zero
    move    $a3,$zero
    move    $a0,$zero
    mfc0    $t2,$9
cfr_stream:
    /* 22 issued instructions per word. The last group's pointer,
       branch and delay slot are part of its 22 instructions. The
       dependent sum is separated from LW by independent integer work. */
    .macro cfr_gap pairs
    .rept \pairs
    addiu   $t8,$t8,1
    addiu   $t9,$t9,-1
    .endr
    .endm
    lw      $t6,0($s1)
cfr_first_gap:
    cfr_gap 10
    addu    $v1,$v1,$t6
    lw      $t6,4($s1)
cfr_second_gap:
    cfr_gap 10
    addu    $v1,$v1,$t6
    lw      $t6,8($s1)
    cfr_gap 10
    addu    $v1,$v1,$t6
    lw      $t6,12($s1)
    cfr_gap 9
    addiu   $s1,$s1,16
    bne     $s1,$s2,cfr_stream
     addu   $v1,$v1,$t6
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9

    sw      $t0,CFR_OPEN+0($s0)
    sw      $t1,CFR_OPEN+4($s0)
    sw      $t2,CFR_OPEN+8($s0)
    sw      $t3,CFR_CLOSE+0($s0)
    sw      $t4,CFR_CLOSE+4($s0)
    sw      $t5,CFR_CLOSE+8($s0)
    sw      $s6,CFR_PRIME_WORD($s0)
    sw      $s7,CFR_PRIME_COUNT($s0)
    sw      $v1,CFR_SUM($s0)
    sw      $t6,CFR_LAST($s0)
    sw      $s3,CFR_TAPS+0($s0)
    sw      $s4,CFR_TAPS+4($s0)
    sw      $s5,CFR_TAPS+8($s0)
    sw      $k0,CFR_TAPS+12($s0)
    sw      $k1,CFR_TAPS+16($s0)
    sw      $a3,CFR_TAPS+20($s0)
    li      $a2,0xa4700010
    mfc0    $k0,$9
    lw      $k1,0($a2)
    addiu   $v0,$s0,CFR_POST
    bal     .Lcfr_edge
     nop
    bal     .Lcfr_edge
     addiu  $v0,$v0,12
    bal     .Lcfr_edge
     addiu  $v0,$v0,12

    /* Inspect the tags before C, a store or a readback can replace them. */
    lw      $t0,CFR_DATA($s0)
    li      $t3,0x0fffffc0
    li      $a3,0x1ffff000
    move    $t4,$zero
9:  cache   0x05,0($t0)
    and     $t2,$t0,$a3
    srl     $t2,$t2,4
    ori     $t2,$t2,0xc0
    mfc0    $t1,$28
    and     $t1,$t1,$t3
    xor     $t2,$t2,$t1
    sltu    $t2,$zero,$t2
    addu    $t4,$t4,$t2
    addiu   $t0,$t0,16
    bne     $t0,$s2,9b
     nop
    sw      $t1,CFR_AFTER_TAG($s0)
    sw      $t4,CFR_AFTER_ERRORS($s0)
    ori     $t0,$zero,1
    sw      $t0,CFR_DONE($s0)
.Lcfr_return:
    lw      $t0,CFR_SAVED+72($s0)
    lw      $t1,CFR_SAVED+76($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,CFR_SAVED+0($s0)
    ld      $s1,CFR_SAVED+16($s0)
    ld      $s2,CFR_SAVED+24($s0)
    ld      $s3,CFR_SAVED+32($s0)
    ld      $s4,CFR_SAVED+40($s0)
    ld      $s5,CFR_SAVED+48($s0)
    ld      $s6,CFR_SAVED+56($s0)
    ld      $s7,CFR_SAVED+64($s0)
    jr      $ra
     ld     $s0,CFR_SAVED+8($s0)

.Lcfr_edge:
    /* Previous read's opening and changed read's close, as in the
       pre-field store sampler. Preserve the observed BANK direction. */
    mfc0    $v1,$9
    addiu   $v1,$v1,12000
    .balign 32
10: mfc0    $t0,$9
    lw      $t4,0($a2)
    mfc0    $t1,$9
    xor     $t5,$k1,$t4
    sll     $t5,$t5,15
    bltz    $t5,11f
     subu   $t5,$t1,$v1
    move    $k0,$t0
    bltz    $t5,10b
     move   $k1,$t4
    b       .Lcfr_return
     nop
11: sw      $k0,0($v0)
    sw      $t1,4($v0)
    sw      $t4,8($v0)
    subu    $t2,$t1,$k0
    srl     $t2,$t2,1
    addu    $t2,$t2,$k0
    move    $k0,$t0
    jr      $ra
     move   $k1,$t4
    .org cfr_image+CFR_CODE_BYTES

    /* The witnessed holdout substitutes register operations for the
       first two ALU gaps. Every line executes the same path. The taps
       mark first-LW return in the selected lines and survive until close. */
    .macro cfr_keep line,reg
    xori    $t8,$a0,\line
    sltiu   $t8,$t8,1
    subu    $t8,$zero,$t8
    and     $t8,$t8,$t7
    or      \reg,\reg,$t8
    .endm
cfr_observe_first:
    mfc0    $t7,$9
    addiu   $a0,$a0,1
    addiu   $t9,$t9,-1
    mfc0    $t8,$9
    sll     $t3,$t7,1
    srl     $t3,$t3,1
    subu    $t8,$t8,$t7
    addiu   $t8,$t8,-1
    sll     $t8,$t8,31
    or      $t7,$t3,$t8          /* Pack the observed half and low 31 Count bits. */
    cfr_keep 1,$s3
    cfr_keep 2,$s4
cfr_observe_second:
    cfr_keep 3,$s5
    cfr_keep 32,$k0
    cfr_keep 33,$k1
    cfr_keep 34,$a3
cfr_observe_end:
    .set pop
