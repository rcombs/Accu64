#include "ifetch_count_reset_layout.h"
#include "ifetch_dmem_copy_layout.h"
#include "ifetch_sp_branch_distance_layout.h"

    .set noreorder
    .section .rodata.accu64.after_scopes.final.999.zzz_sp_branch_distance,"a",@progbits
    .balign 32
    .globl sbd_prefix,sbd_ops
sbd_prefix:
    /* No memory operands in the body before the isolated store. SCR
       carries the enclosing opening triplet in t3/t4/t5. */
    lui     $t6,0xa400
    ori     $t6,$t6,DCC_DEST & 0xffff
    ori     $a3,$zero,SBD_PAYLOAD
    ori     $t2,$zero,1
    or      $a2,$zero,$zero
    .org sbd_prefix+4*(SBD_STORE_SLOT-4)
    mfc0    $v1,$9
    nop
    nop
    or      $t1,$zero,$zero

sbd_ops:
    or      $t1,$zero,$zero
    sw      $a3,0($t6)
    bne     $t2,$t2,1f
     nop
1:  beq     $t2,$t2,2f
     nop
2:  ori     $a2,$a2,1
    ori     $a2,$a2,2
    ori     $a2,$a2,4
    mfc0    $v0,$9
    sync
    mfc0    $t9,$9
    jr      $ra
     nop
