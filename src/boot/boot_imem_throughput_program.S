#include "boot_imem_throughput.h"

    .set noreorder
    .set noat
    .section .rodata.boot_imem_throughput,"a",@progbits
    .balign 32
    .globl eit_runner, eit_uncached, eit_alu, eit_local, eit_multiply
eit_runner:
    /* Uses only O32 caller-saved registers. The late run warms the
       caller in scratch RAM. All timing and return state stays in registers. */
    move    $t9,$ra
    bal     1f
     move   $t8,$a0
1:
    addiu   $t3,$ra,eit_runner-1b
    addiu   $t4,$t3,EIT_RUNNER_BYTES
2:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,2b
     nop
    sync

.Leit_launch:
    addiu   $a0,$a1,-1
    lui     $a1,EIT_DATA>>16
    ori     $a1,$a1,EIT_DATA&0xffff
    lui     $t7,EIT_TARGET>>16
    ori     $t7,$t7,EIT_TARGET&0xffff
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    jalr    $t7
     nop
    mfc0    $a1,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $t5,$9

    sw      $t0,EIT_OPEN($t8)
    sw      $t1,EIT_OPEN+4($t8)
    sw      $t2,EIT_OPEN+8($t8)
    sw      $a1,EIT_CLOSE($t8)
    sw      $a2,EIT_CLOSE+4($t8)
    sw      $t5,EIT_CLOSE+8($t8)
    sw      $v0,EIT_ENTRY($t8)
    sw      $v1,EIT_TERMINAL($t8)
    sw      $a3,EIT_DRAIN($t8)
    sw      $a0,EIT_TRIPS($t8)
    sw      $t6,EIT_MISMATCH($t8)
    sw      $t3,EIT_PRODUCT_LO($t8)
    sw      $t4,EIT_PRODUCT_HI($t8)
    sw      $t7,EIT_PRODUCT_USE($t8)
    ori     $t5,$zero,1
    sw      $t5,EIT_DONE($t8)
    jr      $t9
     nop
eit_uncached:
    /* Before training, take the same cuts straight from SP IMEM. */
    move    $t9,$ra
    b       .Leit_launch
     move   $t8,$a0
    .org eit_runner+EIT_RUNNER_BYTES

    .macro eit_body name, memory, multiply
    .balign 32
\name:
    lui     $a2,EIT_A>>16
    ori     $a2,$a2,EIT_A&0xffff
    lui     $t5,EIT_B>>16
    ori     $t5,$t5,EIT_B&0xffff
    move    $t6,$zero
    move    $t7,$zero
    move    $a3,$zero
    mfc0    $v0,$9
    /* The same 16 issued instructions, including branch and delay slot,
       occupy the same IMEM addresses in all three images. */
1:
    .if \memory
    lw      $t3,4($a1)
    lw      $t4,8($a1)
    .else
    move    $t3,$a2
    move    $t4,$t5
    .endif
    xor     $t3,$t3,$a2
    xor     $t4,$t4,$t5
    or      $t6,$t6,$t3
    or      $t6,$t6,$t4
    .if \memory
    sw      $a2,12($a1)
    sw      $t5,16($a1)
    .else
    nop
    nop
    .endif
    .if \multiply
    multu   $a2,$t5
    .else
    nop
    .endif
    addiu   $a3,$a3,1
    .if \multiply
    mflo    $t3
    mfhi    $t4
    .else
    move    $t3,$zero
    move    $t4,$zero
    .endif
    or      $t7,$t7,$t3
    or      $t7,$t7,$t4
    bnez    $a0,1b
     addiu  $a0,$a0,-1
    .if . - 1b != 16*4
    .error "EIT1 loop must contain 16 instructions"
    .endif
    mfc0    $v1,$9
    move    $a0,$a3
    nop
    nop
    mfc0    $a3,$9
    jr      $ra
     nop
    .org \name+EIT_IMAGE_BYTES
    .endm
    eit_body eit_alu,0,0
    eit_body eit_local,1,0
    eit_body eit_multiply,1,1
