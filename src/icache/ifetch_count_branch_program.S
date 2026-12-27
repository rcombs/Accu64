#include "ifetch_count_reset_layout.h"

    .set push
    .set noreorder
    .section .rodata.ifetch_count_branch,"a",@progbits
    .balign 32
    .globl cbi_body, cbi_body_end, cbi_equal_branch, cbi_spin, cbi_open_store, cbi_consumers
cbi_body:
    or      $v0,$s3,$zero
    addiu   $a3,$s1,-16
    or      $t0,$zero,$zero
    ori     $a1,$zero,SCR_TAG
    nop
    /* The opening MFC0 is at +0x14, as in the cold DMEM sequence.
       Keep the branch, its delay slot, the loop and both stores in order. */
    mfc0    $v1,$9
cbi_equal_branch:
    beqz    $v0,cbi_open_store
     addu   $a0,$v1,$v0
cbi_spin:
    mfc0    $t0,$9
    subu    $t0,$t0,$a0
    bltz    $t0,cbi_spin
     nop
cbi_open_store:
    sw      $v1,16($a3)
    mfc0    $v0,$9
    sw      $v0,8($a3)
    /* Recover the last loop read from the signed difference, outside
       the copied interval. A bypass leaves t0 at zero. */
    addu    $a3,$t0,$a0
    jr      $ra
     nop
cbi_body_end:

cbi_consumers:
    beqz    $v0,1f
1:  sw      $s6,16($a3)         /* First control, also template delay slot. */
    or      $t1,$s6,$zero       /* Second control, no SP data access. */
    .set pop
