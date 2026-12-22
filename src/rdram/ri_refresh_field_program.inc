#include "ri_refresh_field_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.refresh_field_service,"a",@progbits
    .balign 32
    .globl accu_rfh_runner, accu_rfh_runner_end, accu_rfh_body

    .macro rfh_record offset
    sw      $t2,\offset+0($s0)
    sw      $t4,\offset+4($s0)
    sw      $t5,\offset+8($s0)
    move    $t1,$t5
    move    $t2,$t3
    .endm

    .macro rfh_next stage
    bal     .Lrfh_edge
     nop
    beqz    $t6,.Lrfh_return
     ori    $a0,$zero,\stage
    .endm

    .macro rfh_tag op, address, offset
    li      $t9,\address
    cache   \op,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

accu_rfh_runner:
    /* a0 trace, a1 signed schedule offset, a2 access class and target
       polarity, a3 nominal BANK period in Count. */
    daddiu  $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    move    $s2,$a3
    move    $s3,$a1
    andi    $s4,$a2,4
    xori    $s4,$s4,4
    sll     $s4,$s4,14        /* Anchor polarity is opposite the target. */
    andi    $s7,$a2,3
    li      $s5,RFH_DATA
    li      $s6,RFH_TARGET
    li      $t9,RFH_RUNNER
    addiu   $t1,$t9,accu_rfh_runner_end-accu_rfh_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop
    cache   0x14,0($s6)
    cache   0x14,32($s6)
    li      $t9,RFH_SHAM
    addiu   $t0,$s7,-1
    bnez    $t0,2f
     nop
    li      $t9,RFH_ALIAS
2:  cache   0x14,0($t9)
    li      $t9,RFH_RUNNER
    cache   0x14,0($t9)
    addiu   $t0,$s7,-2
    bnez    $t0,3f
     move   $t9,$s5
    li      $t9,RFH_DATA_ALIAS
3:  lw      $t0,0($t9)
    addiu   $t0,$s7,-3
    bnez    $t0,4f
     nop
    li      $s5,0xa4400010    /* Independent VI_CURRENT control. */
4:  rfh_tag 0x04,RFH_TARGET,RFH_PRE_I
    rfh_tag 0x05,RFH_DATA,RFH_PRE_D
    sync
    mfc0    $t2,$9
    lw      $t1,0($s1)
    sw      $t1,RFH_INITIAL($s0)

    rfh_next 0
    lui     $t7,1
    and     $t7,$t7,$t5
    beq     $t7,$s4,5f
     nop
    move    $t1,$t5
    move    $t2,$t3
    rfh_next 0
5:  rfh_record RFH_PRE
    rfh_next 1
    rfh_record RFH_PRE+12
    rfh_next 2

    /* Keep the final anchor, gate and access stamps in registers. The
       only data access from this anchor through close is the timed LW. */
    addu    $a0,$t4,$s2
    addu    $a0,$a0,$s3
6:  mfc0    $t0,$9
    subu    $t0,$t0,$a0
    bltz    $t0,6b
     nop
    b       .Lrfh_open
     nop

    .org accu_rfh_runner+RFH_OPEN_OFF
.Lrfh_open:
    mfc0    $a1,$9
    jr      $s6
     nop

    .org accu_rfh_runner+RFH_FINISH_OFF
    mfc0    $t6,$9
    lw      $t8,0($s1)
    mfc0    $t9,$9
    sw      $t2,RFH_PRE+24($s0)
    sw      $t4,RFH_PRE+28($s0)
    sw      $t5,RFH_PRE+32($s0)
    sw      $t6,RFH_POST_READ($s0)
    sw      $t9,RFH_POST_READ+4($s0)
    sw      $t8,RFH_POST_READ+8($s0)
    sw      $a0,RFH_GATE($s0)
    sw      $a1,RFH_OPEN($s0)
    sw      $a2,RFH_FIRST($s0)
    sw      $a3,RFH_LOAD($s0)
    sw      $v1,RFH_CLOSE($s0)
    sw      $v0,RFH_VALUE($s0)
    rfh_tag 0x04,RFH_TARGET,RFH_POST_I
    rfh_tag 0x05,RFH_DATA,RFH_POST_D
    lw      $t8,RFH_POST_READ+8($s0)
    lw      $t5,RFH_PRE+32($s0)
    lw      $t6,RFH_POST_READ($s0)
    lw      $t9,RFH_POST_READ+4($s0)
    xor     $t7,$t5,$t8
    sll     $t7,$t7,15
    bltz    $t7,7f
     move   $t1,$t8
    move    $t2,$t6
    rfh_next 3
    b       8f
     nop
7:  lw      $t2,RFH_PRE+24($s0)
    move    $t3,$t6
    move    $t4,$t9
    move    $t5,$t8
8:  rfh_record RFH_POST
    rfh_next 4
    rfh_record RFH_POST+12
    ori     $a0,$zero,5

.Lrfh_return:
    sw      $a0,RFH_STAGE($s0)
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,96

    /* t1 is the old RI sample and t2 the last pre-read Count. Return the
       changed sample and both of its Count stamps, or a bounded timeout. */
.Lrfh_edge:
    ori     $t6,$zero,768
9:  mfc0    $t3,$9
    lw      $t5,0($s1)
    mfc0    $t4,$9
    xor     $t7,$t1,$t5
    sll     $t7,$t7,15
    bltz    $t7,10f
     nop
    addiu   $t6,$t6,-1
    bnez    $t6,9b
     move   $t2,$t3
10: jr      $ra
     nop

    .balign 32,0
accu_rfh_runner_end:

accu_rfh_body:
    /* §11.3.3: the first Count at the JR target follows the 32-byte
       I-cache refill. The next stamp and dependent LW bound data use
       independently (§§4.6.5–7, 11.3.2). Count runs at half rate (§6.3.3). */
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9
    lw      $v0,0($s5)
    addu    $v0,$v0,$zero
    mfc0    $v1,$9
    nop
    .word   0x08000000 | (((RFH_RUNNER + RFH_FINISH_OFF) >> 2) & 0x03ffffff)
     nop
    .org accu_rfh_body+RFH_BODY_BYTES
    .set pop
