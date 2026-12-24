#include "pi_delivery_refresh_layout.h"

    .balign 32,0
    .globl pdr_image, pdr_image_end, pdr_offer, pdr_cause
pdr_image:
    move    $t0,$sp
    li      $sp,PDT_CALL_STACK-80
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    move    $t0,$a1
    addiu   $t1,$a1,pdr_image_end-pdr_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $s2,PDR_DELAY($s0)
    lw      $a2,PDR_LENGTH($s0)
    andi    $s4,$s2,1
    srl     $s2,$s2,1
    addiu   $t9,$a1,.Lpdr_open-pdr_image
    lui     $s1,0xa470
    lui     $v1,0xa460
    lui     $s3,1
    mfc0    $t0,$9
    lw      $t1,16($s1)
    addiu   $t5,$t0,24000
2:  mfc0    $t2,$9
    lw      $t3,16($s1)
    mfc0    $t4,$9
    xor     $t6,$t1,$t3
    and     $t6,$t6,$t3
    beq     $t6,$s3,3f
     subu   $t7,$t4,$t5
    move    $t0,$t2
    bltz    $t7,2b
     move   $t1,$t3
    b       .Lpdr_exit
     nop
3:  sw      $t1,PDR_RI_OLD($s0)
    move    $s5,$t0
    move    $s6,$t3
    move    $s7,$t4
    lui     $t1,0xa440
    lw      $t1,16($t1)
    sw      $t1,PDR_BEAM($s0)
    addu    $s2,$s2,$s7
    addiu   $t5,$s2,-48
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t5
    bltz    $t0,4b
     ori    $t7,$zero,2

    /* Count advances every other CPU clock (VR4300 UM §6.3.3).
       Stamps three instructions apart recover the second stamp's
       half. Enter the NOP pad to hit the requested Count and half at
       the third launch stamp. There are 23 fixed clocks to that stamp
       from the second phase-detection read, excluding the pad. */
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    subu    $t2,$t3,$t2
    subu    $t2,$t7,$t2
    subu    $t4,$s2,$t3
    sll     $t4,$t4,1
    addu    $t4,$t4,$s4
    subu    $t4,$t4,$t2
    addiu   $t4,$t4,-24
    sltiu   $t0,$t4,PDR_PAD_CYCLES+1
    beqz    $t0,.Lpdr_exit
     sll    $t4,$t4,2
    subu    $t9,$t9,$t4
    jr      $t9
     nop
    .rept PDR_PAD_CYCLES
    nop
    .endr
.Lpdr_open:
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
    nop
    nop
    nop
    nop
    mfc0    $s2,$9
pdr_offer:
    sw      $a2,12($v1)
    mfc0    $s4,$9
    ori     $t5,$zero,PDT_WAIT
    addu    $t5,$s4,$t5
    move    $a3,$s4
    /* Cause.IP2 (VR4300 UM §6.3.6) and Count only during the transfer.
       As in PDT1, negative iterations are eight CPU clocks apart. */
pdr_cause:
    mfc0    $t1,$9
    mfc0    $t2,$13
    mfc0    $t3,$9
    andi    $t0,$t2,0x400
    bnez    $t0,5f
     subu   $t0,$t3,$t5
    bltz    $t0,pdr_cause
     move   $a3,$t1
5:  sw      $s6,PDR_RI_NEW($s0)
    sw      $s5,PDR_EDGE_LO($s0)
    sw      $s7,PDR_EDGE_HI($s0)
    sw      $a0,PDR_PHASE($s0)
    sw      $a1,PDR_PHASE+4($s0)
    sw      $s2,PDR_PHASE+8($s0)
    sw      $s4,PDR_CLOSE($s0)
    sw      $a3,PDR_CLEAR($s0)
    sw      $t3,PDR_PENDING($s0)
    sw      $t2,PDR_CAUSE($s0)
.Lpdr_exit:
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     move   $sp,$t0
    .balign 32,0
pdr_image_end:
