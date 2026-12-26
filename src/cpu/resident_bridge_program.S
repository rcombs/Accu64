#include "resident_bridge_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.resident_bridge,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rbi_image, rbi_port, rbi_ops
rbi_image:
    /* a0 = fixed work area, a1 = installed entry, a2 = row primer
       address, a3 = phase. The save frame is dead while timing. */
    move    $t0,$sp
    addiu   $sp,$a0,RBI_STACK_TOP-80
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    addiu   $t0,$a1,RBI_CODE_BYTES
    move    $t1,$a1
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop
    addiu   $t9,$a1,.Lrunway-rbi_image+20
    addiu   $a0,$a1,RBI_PORT_OFF
    move    $t8,$a2
    ld      $a2,RBI_EXPECT($s0)
    lw      $a1,RBI_USE($s0)
    lw      $s3,RBI_ORIGIN($s0)
    lw      $s4,RBI_BASE($s0)
    lw      $s7,RBI_TURNS($s0)
    lui     $t0,%hi(RBI_RESIDENT)
    addiu   $t0,$t0,%lo(RBI_RESIDENT)
    ori     $v0,$zero,RBI_ALU
    move    $s6,$zero
    lw      $t1,0($t0)
    or      $t1,$t1,$zero
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    cache   0x04,0($a0)
    nop
    nop
    mfc0    $t2,$28
    sw      $t1,RBI_D_TAGS($s0)
    sw      $t2,RBI_I_TAGS($s0)
    sync
    /* The last RDRAM transaction before the first measured pair opens
       the payload row. After it, all code, operands and stamps stay hot. */
    lw      $t8,0($t8)
    or      $t8,$t8,$zero
    accu_count_phase_jump $s3
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lfirst
     move   $t6,$s4

.Lfirst:
    mfc0    $s1,$9
    .rept 5
    nop
    .endr
    bal     .Lturn
     nop
    b       .Lfirst_return
     nop

    .org rbi_image+RBI_PORT_OFF-24
.Lturn:
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    nop                         /* Prior instruction with spacer. */
    or      $t0,$t0,$zero       /* Adjacent prior instruction. */
rbi_port:
    lw      $a3,16($t6)         /* RHC1's register observer at 0x802861d8. */
    srl     $t7,$a3,16
    sync
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t3,$9
    jr      $ra
     nop

    /* Four 16-bit Count offsets fit in one GPR. Mask each after SUBU so
       a Count wrap or an unexpectedly long visit cannot spill fields. */
    .macro record target
    subu    $t1,$t1,$s1
    subu    $t2,$t2,$s1
    subu    $v1,$v1,$s1
    subu    $t3,$t3,$s1
    dsll32  $t1,$t1,16
    andi    $t2,$t2,0xffff
    andi    $v1,$v1,0xffff
    andi    $t3,$t3,0xffff
    dsll32  $t2,$t2,0
    dsll    $v1,$v1,16
    or      $t1,$t1,$t2
    or      $v1,$v1,$t3
    or      \target,$t1,$v1
    xor     $t4,$a3,$a2
    xor     $t5,$t7,$a1
    or      $s6,$s6,$t4
    or      $s6,$s6,$t5
    addiu   $s7,$s7,-1
    .endm

.Lfirst_return:
    record  $s2
    beqz    $s7,.Ldone
     nop
    bal     .Lturn
     nop
    b       .Lsecond_return
     nop
.Lsecond_return:
    record  $s3
    beqz    $s7,.Ldone
     nop
    bal     .Lturn
     nop
    b       .Lthird_return
     nop
.Lthird_return:
    record  $s4
    beqz    $s7,.Ldone
     nop
    bal     .Lturn
     nop
    b       .Lfourth_return
     nop
.Lfourth_return:
    record  $s5
.Ldone:
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    cache   0x04,0($a0)
    nop
    nop
    mfc0    $t2,$28
    sw      $s1,RBI_EPOCH($s0)
    sw      $t8,RBI_PRIME($s0)
    sw      $t1,RBI_D_TAGS+4($s0)
    sw      $t2,RBI_I_TAGS+4($s0)
    sd      $s2,RBI_STAMPS($s0)
    sd      $s3,RBI_STAMPS+8($s0)
    sd      $s4,RBI_STAMPS+16($s0)
    sd      $s5,RBI_STAMPS+24($s0)
    sd      $a3,RBI_VALUE($s0)
    sd      $t0,RBI_POINTER($s0)
    sd      $s6,RBI_MISMATCH($s0)
    sw      $t7,RBI_CONSUMED($s0)
    sw      $t6,RBI_FINAL_BASE($s0)
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0

    .org rbi_image+RBI_CODE_BYTES
rbi_ops:
    or      $t0,$t0,$zero
    lw      $t0,0($t0)
    lw      $t6,0($t0)
    lw      $a3,0($t0)
    ld      $t0,0($t0)
    ld      $a3,16($t6)
    or      $t7,$v0,$zero
    .set pop

#include "return_branch_program.inc"
