#include "irq_vector_clock_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits

    .balign 32
    .globl irqv_image, irqv_runway
irqv_image:
    /* Nothing outside the fixed image or vector executes after warming.
       All inputs and both timing witnesses stay in registers until the
       last vector stamp. Sample stores begin only after that stamp. */
    li      $t0,IRQV_CODE
    addiu   $t1,$t0,IRQV_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t9,IRQV_VECTOR
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    li      $t8,IRQV_CODE
    addiu   $t8,$t8,.Lcollect-irqv_image
    andi    $v1,$a3,IRQV_MASKED_ARM
    srl     $v1,$v1,1
    addiu   $v1,$v1,-1
    andi    $v1,$v1,IRQV_IP7 | 1
    or      $v0,$a1,$v1
    andi    $a3,$a3,1

    /* Program Compare with room for a late phase gate. Finish all CP0
       writes and readbacks before the gate samples Count. */
    mfc0    $t6,$9
    nop
    nop
    addiu   $t6,$t6,IRQV_ARM_LEAD
    subu    $k0,$t6,$a2       /* Desired Count at the last opening read. */
    mtc0    $t6,$11
    nop
    nop
    nop
    mfc0    $t7,$13
    mfc0    $v1,$11
    mtc0    $v0,$12
    move    $v0,$v1
    addiu   $v1,$k0,-IRQV_GATE_LEAD
    li      $k1,128
1:  mfc0    $t4,$9
    nop
    nop
    subu    $t5,$t4,$v1
    bgez    $t5,2f
     addiu  $k1,$k1,-1
    bnez    $k1,1b
     nop
2:

    /* VR4300 UM §§6.3.3–6.3.4: Count ticks every other CPU clock.
       After the bounded eight-slot poll, the three-clock pair gives
       the half of the second read in bit 0 of the difference. The
       NOP slide reaches the chosen absolute Count and half. */
    mfc0    $t4,$9
    nop
    nop
.Lbase:
    mfc0    $t5,$9
    nop
    nop
    subu    $t0,$k0,$t5
    sll     $t0,$t0,1
    addu    $t0,$t0,$a3
    subu    $v1,$t5,$t4
    andi    $v1,$v1,1
    subu    $t0,$t0,$v1
    addiu   $t0,$t0,-.Lfixed_clocks
    sltiu   $v1,$t0,IRQV_PAD_SLOTS+1
    subu    $v1,$zero,$v1
    and     $t0,$t0,$v1       /* An invalid pad reaches the checked opening. */
    sll     $t0,$t0,2
    li      $v1,IRQV_CODE
    addiu   $v1,$v1,.Lpad_end-irqv_image
    subu    $v1,$v1,$t0
    move    $a2,$zero
    jr      $v1
     move   $t0,$zero
.Lpad_start:
    .rept IRQV_PAD_SLOTS
    nop
    .endr
.Lpad_end:
    b       .Lopening
     nop
.Lpad_branch_end:

    .balign 32
.Lopening:
    /* 3/5 clocks recover the last pre-runway half. The next
       instruction is runway slot zero, with no transfer in between. */
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    nop
    nop
    nop
    nop
.Lopen:
    mfc0    $t3,$9
    .equ .Lfixed_clocks, ((.Lpad_start-.Lbase) + (.Lpad_branch_end-.Lpad_end) + (.Lopen-.Lopening))/4
irqv_runway:
    .rept IRQV_RUNWAY_SLOTS
    addiu   $t0,$t0,1
    .endr
    /* Masked control and finite recovery for a missing interrupt. */
    jr      $t9
     nop

    .balign 32
.Ljump_stamps:
    /* First stamp was in the vector jump delay slot. */
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $v1,$9
.Lcollect:
    sw      $t1,IRQV_STAMPS+0($a0)
    sw      $t2,IRQV_STAMPS+4($a0)
    sw      $t3,IRQV_STAMPS+8($a0)
    sw      $k0,IRQV_STAMPS+12($a0)
    sw      $k1,IRQV_STAMPS+16($a0)
    sw      $v1,IRQV_STAMPS+20($a0)
    sw      $t4,IRQV_BASE_LO($a0)
    sw      $t5,IRQV_BASE_HI($a0)
    sw      $t6,IRQV_COMPARE($a0)
    sw      $v0,IRQV_COMPARE_READ($a0)
    sw      $t7,IRQV_ARM_CAUSE($a0)
    sw      $t0,IRQV_WORK($a0)
    sw      $a2,IRQV_MARKER($a0)
    mfc0    $t1,$13
    mfc0    $t2,$14
    mfc0    $t3,$12
    lui     $t4,0x4000
    addu    $t4,$t4,$t6
    sw      $t1,IRQV_CAUSE($a0)
    sw      $t2,IRQV_EPC($a0)
    sw      $t3,IRQV_STATUS($a0)
    mtc0    $t4,$11
    andi    $t3,$t3,2
    or      $t4,$t3,$a1
    mtc0    $t4,$12
    beqz    $t3,.Lresume
     nop
    li      $t4,IRQV_CODE
    addiu   $t4,$t4,.Lresume-irqv_image
    mtc0    $t4,$14
    nop
    nop
    nop
    eret
.Lresume:
    mfc0    $t1,$12
    mfc0    $t2,$13
    li      $t3,1
    sw      $t1,IRQV_RESUME_STATUS($a0)
    sw      $t2,IRQV_RESUME_CAUSE($a0)
    sw      $t3,IRQV_COMPLETE($a0)
    jr      $ra
     nop
    .org irqv_image+IRQV_CODE_BYTES

    .globl irqv_direct_vector, irqv_integer_vector, irqv_jump_vector
irqv_direct_vector:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $v1,$9
    jr      $t8
     nop
    .org irqv_direct_vector+IRQV_VECTOR_BYTES

irqv_integer_vector:
    addiu   $a2,$a2,1
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $v1,$9
    jr      $t8
     nop
    .org irqv_integer_vector+IRQV_VECTOR_BYTES

irqv_jump_vector:
    .word   0x08000000 | (((IRQV_CODE + .Ljump_stamps - irqv_image) >> 2) & 0x03ffffff)
     mfc0   $k0,$9
    .org irqv_jump_vector+IRQV_VECTOR_BYTES
    .set pop
