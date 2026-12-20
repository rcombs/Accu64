#include "cart_issuer_posting_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl cpw_runner, cpw_runner_end

cpw_runner:
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $ra,8($sp)
    move    $s0,$a0
    lw      $a1,CPW_ENTRY($s0)
    lw      $a0,CPW_TARGET($s0)
    lw      $a3,CPW_PHASE($s0)
    li      $t0,CPW_CODE
    addiu   $t1,$t0,cpw_runner_end-cpw_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* KSEG0 is below KSEG1 as a 32-bit unsigned address. */
    lui     $t1,0xa000
    sltu    $t1,$a1,$t1
    beqz    $t1,2f
     nop
    cache   0x14,0($a1)
    cache   0x14,32($a1)
    cache   0x14,CPW_BODY_BYTES-4($a1)
2:  lui     $a2,0xa440
    lw      $t0,16($a2)
    sw      $t0,CPW_BEAM($s0)
    lui     $v1,0xa470
    lw      $t5,16($v1)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
3:  mfc0    $t2,$9
    lw      $t6,16($v1)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,4f
     and    $t7,$t6,$t9
    bnez    $t7,5f
     nop
4:  subu    $t7,$t3,$t8
    bltz    $t7,3b
     move   $t5,$t6
    b       6f
     sw     $t6,CPW_RI+8($s0)
5:  sw      $t2,CPW_RI($s0)
    sw      $t3,CPW_RI+4($s0)
    sw      $t6,CPW_RI+8($s0)
6:  addiu   $t3,$t3,VWT_AGE
    li      $t2,CPW_VALUE
7:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,7b
     nop
    li      $t9,CPW_CODE
    addiu   $t9,$t9,.Lcpw_phase-cpw_runner+20
    accu_count_phase_jump
.Lcpw_phase:
    .space 20,0
    b       .Lcpw_call
     nop
    .balign 32
.Lcpw_call:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $a1
     nop
    mfc0    $t7,$9
    sw      $t0,CPW_COUNT+0($s0)
    sw      $t1,CPW_COUNT+4($s0)
    sw      $t3,CPW_COUNT+8($s0)
    sw      $t4,CPW_COUNT+12($s0)
    sw      $t5,CPW_COUNT+16($s0)
    sw      $t6,CPW_COUNT+20($s0)
    sw      $t7,CPW_COUNT+24($s0)
    sw      $t8,CPW_COUNT+28($s0)
    sw      $v0,CPW_LOADED($s0)
    sw      $t9,CPW_MARKER($s0)
    lw      $t0,16($v1)
    sw      $t0,CPW_RI+12($s0)
    lw      $t0,16($a2)
    sw      $t0,CPW_BEAM+4($s0)
    ld      $s0,0($sp)
    ld      $ra,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .balign 32
cpw_runner_end:

    /* The loaded overlay maps these exact bytes back to a read-only ROM
       span. Each replica has the same low ROM address bits and uses only
       registers for state. VR4300 UM §§4.9, 6.3.3 and 12.6.3 describe the
       write buffer, half-rate Count, and uncached write requests. */
    .macro cpw_block name,words,store
    .balign CPW_ROM_STRIDE
\name:
    mfc0    $t4,$9
    .set cpw_offset, (CPW_WORDS-\words)*4
    .rept \words
    .if \store
    sw      $t2,cpw_offset($a0)
    .else
    nop
    .endif
    .set cpw_offset, cpw_offset+4
    .endr
    mfc0    $t5,$9
    lw      $v0,(CPW_WORDS-1)*4($a0)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    mfc0    $t8,$9
    jr      $ra
     ori    $t9,$zero,CPW_COOKIE+\words*2+\store
    .org \name+CPW_BODY_BYTES
    .endm

    .globl cpw_blocks, cpw_blocks_end
    .balign CPW_ROM_STRIDE
cpw_blocks:
    cpw_block .Ldry1,1,0
    cpw_block .Lsw1,1,1
    cpw_block .Ldry5,5,0
    cpw_block .Lsw5,5,1
    cpw_block .Ldry8,8,0
    cpw_block .Lsw8,8,1
    .balign CPW_ROM_STRIDE
cpw_blocks_end:
    .set pop
