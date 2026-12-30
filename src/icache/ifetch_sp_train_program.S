#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_copy_layout.h"
#include "ifetch_sp_train_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_train,"a",@progbits
    .balign 32
    .globl sml_body, sml_slots, sml_rot_branch
sml_body:
    /* SCR1 passes the trip count in s3 and the first store value in s6.
       VR4300 UM §§4.3 and 6.3.3: the backedge has one delay slot,
       and the two Count taps enclose the complete instruction train. */
    mfc0    $t9,$9
    lui     $t2,0xa400
    move    $t6,$s3
    /* The copied caller retains the opening BANK bracket in s4/s5. */
    ori     $v0,$zero,SML_POISON1
    ori     $v1,$zero,SML_POISON2
    ori     $t1,$zero,SMT_SECOND_DATA
    .rept SML_PREFIX-6
    or      $t8,$s6,$zero
    .endr
.Ltrip:
    /* Exchange only the designated operations. Each sham is
       independent of the loads, counter and address registers. */
    .rept SML_TRIP-3
    or      $t8,$s6,$zero
    .endr
    addiu   $t6,$t6,-1
    bnez    $t6,.Ltrip
     or     $t8,$s6,$zero
    mfc0    $a2,$9
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    ori     $a1,$zero,SCR_TAG
    jr      $ra
     move   $a3,$t6
    .org sml_body+SCR_BODY_BYTES
sml_slots:
    sw      $s6,SML_DEST & 0xffff($t2)
    sw      $t1,(SML_DEST+4) & 0xffff($t2)
    lw      $v0,SML_SOURCE & 0xffff($t2)
    lw      $v1,(SML_SOURCE+4) & 0xffff($t2)
sml_rot_branch:
    /* A taken branch to the next sequential PC after its delay
       slot. The straight arm uses the same two ALU slots. */
    b       1f
     or     $t8,$s6,$zero
1:
    .set pop
