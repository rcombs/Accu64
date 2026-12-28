#include "boot_sp_data_turns.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.boot_sp_data_turns,"a",@progbits

    # Each image runs at the same DMEM PC. Only the five group slots and the
    # independent drain operand vary. VR4300 User's Manual §6.3.3 defines
    # half-rate Count. §4.9 covers the write buffer and Ch. 16 covers SYNC.
    .macro bst_group name, spaced, memory, factor=0, adjacent=0
    .balign 4
    .globl bst_\name
bst_\name:
    .if \factor
    or      $t6,$zero,$zero
    or      $t9,$zero,$zero
    /* Move Count across the two inert fetches. The operation and
       branch PCs remain identical to BST1. */
    .if \adjacent
    nop
    nop
    mfc0    $t0,$9
    .else
    mfc0    $t0,$9
    nop
    nop
    .endif
    .else
    nor     $t7,$a1,$zero
    or      $t6,$zero,$zero
    or      $t9,$zero,$zero
    or      $t5,$t7,$zero
    mfc0    $t0,$9
    .endif
    .org bst_\name + BST_GROUP_FIRST
1:
    .if \memory
    sw      $a1,4($a0)
    .else
    or      $t8,$a1,$zero
    .endif
    .if \spaced
    or      $t6,$t6,$t9
    .endif
    .if \memory
    lw      $t4,4($a0)
    sw      $a1,0($a0)
    sw      $a1,0($a0)
    .else
    or      $t4,$t8,$zero
    or      $t5,$a1,$zero
    or      $t5,$a1,$zero
    .endif
    .if !\spaced
    or      $t6,$t6,$t9
    .endif
    addiu   $a2,$a2,-1
    bnez    $a2,1b
     xor    $t9,$t4,$a1
    mfc0    $t1,$9
    or      $t6,$t6,$t9
    mfc0    $t2,$9
    sync
    .org bst_\name + BST_DRAIN_LOAD
    .if \memory
    lw      $t5,0($a0)
    .else
    or      $t5,$t5,$zero
    .endif
    or      $t5,$t5,$zero
    mfc0    $t3,$9
    sw      $t0,0($a3)
    sw      $t1,4($a3)
    sw      $t2,8($a3)
    sw      $t3,12($a3)
    sw      $t4,16($a3)
    sw      $t5,20($a3)
    jr      $ra
     sw     $t6,24($a3)
    .org bst_\name + BST_CODE_BYTES
    .endm

    bst_group memory_tight, 0, 1
    bst_group memory_gap,   1, 1
    bst_group reg_tight,    0, 0
    bst_group reg_gap,      1, 0
    bst_group factor,      0, 1, 1, 0
    bst_group adjacent,    0, 1, 1, 1

    .globl bst_factor_templates
bst_factor_templates:
    or      $t8,$a1,$zero
    or      $t4,$a1,$zero
    or      $t5,$a1,$zero
    or      $t6,$t6,$t9

    # Copy these into the buffered factorial image. The value seed and
    # the issue slots are independent of the opening Count result.
    .globl bst_alias_stores, bst_alias_loads, bst_alias_templates
bst_alias_stores:
    sw      $a1,0($a0)
    sw      $a1,4($a0)
    sw      $a1,8($a0)
    sw      $a1,12($a0)
bst_alias_loads:
    lw      $t4,8($a0)
    lw      $t4,12($a0)
bst_alias_templates:
    nor     $t7,$a1,$zero
    or      $t7,$a1,$zero
    or      $t4,$t7,$zero
    xor     $t9,$t4,$t7
    lw      $t5,16($a0)
    .set pop
