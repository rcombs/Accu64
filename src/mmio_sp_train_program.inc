#include "mmio_sp_train_layout.h"

    .section .rodata.mmio_sp_train_image,"a",@progbits
    .balign 32
    .globl accu_mst_image,accu_mst_image_end,accu_mst_access
    .globl accu_mst_warm_limit,accu_mst_prime_hook,accu_mst_finish_hook
    .globl accu_mst_count_slot,accu_mst_age_slot,accu_mst_first_slot
accu_mst_image:
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
accu_mst_warm_limit:
    addiu   $t0,$a1,accu_mst_image_end-accu_mst_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    lw      $a2,PSP_TARGET($a0)
    lw      $a3,PSP_PHASE($a0)
    lw      $a1,MST_PERIOD($a0)
    lui     $t7,0xa470
    li      $t6,PSP_EDGE_LIMIT
    mfc0    $t9,$9
    sync
2:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,8f
     sll    $t4,$t2,15
    bltz    $t4,2b
     nop
3:  move    $v0,$t0
    move    $v1,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,8f
     sll    $t4,$t2,15
    bgez    $t4,3b
     nop
    sw      $v0,PSP_EDGE_LO($a0)
    sw      $t1,PSP_EDGE_HI($a0)
    sw      $v1,PSP_RI_LO($a0)
    sw      $t2,PSP_RI_HI($a0)
accu_mst_prime_hook:
    addu    $t3,$t1,$a3
    lui     $t7,0xa404
accu_mst_prime_resume:
    ori     $t1,$zero,1
accu_mst_count_slot:
    ori     $t2,$zero,MST_SAMPLES
    move    $t9,$zero
    move    $a3,$zero
4:  mfc0    $t0,$9
    subu    $t4,$t0,$t3
    bltz    $t4,4b
     nop
    sw      $t1,16($t7)
    sync
    mfc0    $s1,$9
    move    $s0,$t0
accu_mst_age_slot:
    addiu   $t3,$t0,MST_START_AGE

    /* VR4300 User's Manual §§4.6.5, 6.3.3. Consume each word
       before closing its Count bracket. All sample state remains
       in registers from the first access through the last. */
    mfc0    $t8,$13
5:  mfc0    $t0,$9
    subu    $t4,$t0,$t3
    bltz    $t4,5b
     nop
    sltu    $v1,$a3,$t4
    beqz    $v1,9f
     nop
    move    $a3,$t4
9:
    mfc0    $t5,$9
accu_mst_access:
    lw      $v0,0($a2)
    xor     $v0,$v0,$zero
    mfc0    $t6,$9
    subu    $t4,$t6,$t5
    addu    $t9,$t9,$t4
accu_mst_first_slot:
    xori    $t4,$t2,MST_SAMPLES
    bnez    $t4,6f
     nop
    move    $t1,$t5
    move    $t7,$t6
6:  addiu   $t2,$t2,-1
    bnez    $t2,5b
     addu   $t3,$t3,$a1

    mfc0    $t4,$13
accu_mst_finish_hook:
    sw      $s0,PSP_RELEASE_LO($a0)
    sw      $s1,PSP_RELEASE_HI($a0)
accu_mst_finish_resume:
    sw      $t1,MST_FIRST_OPEN($a0)
    sw      $t7,MST_FIRST_CLOSE($a0)
    sw      $t5,MST_LAST_OPEN($a0)
    sw      $t6,MST_LAST_CLOSE($a0)
    sw      $t9,MST_SUM($a0)
    sw      $a3,MST_SLIP($a0)
    sw      $t8,PSP_CAUSE_BEFORE($a0)
    sw      $t4,PSP_CAUSE_AFTER($a0)
    sw      $v0,PSP_VALUE($a0)
    b       10f
     move   $v0,$zero
8:  ori     $v0,$zero,1
10: ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .balign 32
accu_mst_image_end:

    .globl accu_mst_prime,accu_mst_finish,accu_mst_pages_end
accu_mst_prime:
    lw      $v0,MST_PRIME_OTHER($a0)
    lw      $v1,MST_PRIME_FIRST($a0)
    mfc0    $t4,$9
    lw      $v0,0($v0)
    lw      $v1,0($v1)
    xor     $t0,$v0,$v1
    mfc0    $t6,$9
    sw      $t4,MST_PRIME_OPEN($a0)
    sw      $t6,MST_PRIME_CLOSE($a0)
    sw      $v0,MST_OTHER_WORD($a0)
    sw      $v1,MST_FIRST_WORD($a0)
    b       accu_mst_prime_resume
     addu   $t3,$t1,$a3

/* In a short visit the SP may still be busy when the final LW returns.
   Keep the sampler resident and use Cause alone until BREAK. */
accu_mst_finish:
    andi    $t2,$t4,0x400
    move    $t0,$s0
    bnez    $t2,3f
     mfc0   $v1,$9
1:  mfc0    $a1,$9
    mfc0    $t2,$13
    mfc0    $v1,$9
    andi    $t2,$t2,0x400
    bnez    $t2,3f
     nop
    move    $t0,$a1
    subu    $t3,$v1,$s0
    sltiu   $t3,$t3,PSP_DONE_AGE
    bnez    $t3,1b
     nop
    b       10b
     ori    $v0,$zero,2
3:  sw      $t0,PSP_IRQ_LO($a0)
    sw      $v1,PSP_IRQ_HI($a0)
    sw      $s0,PSP_RELEASE_LO($a0)
    b       accu_mst_finish_resume
     sw     $s1,PSP_RELEASE_HI($a0)
    .balign 32
    /* Two deterministic single-load openings beside the polled +68 cut.
       VR4300 User's Manual §§4.6.5, 6.3.3. Each extra loop iteration
       adds two CPU clocks. Retain the same Cause read in the branch
       delay slot, and return to the original Count / LW pair. */
    .globl accu_mst_fixed
accu_mst_fixed:
    ori     $t3,$zero,64
    nop
1:  bnez    $t3,1b
     addiu  $t3,$t3,-1
    b       9b
     nop
    .balign 32
accu_mst_pages_end:

    .section .rodata.mmio_sp_train_worker,"a",@progbits
    .balign 8
    .globl accu_mst_worker,accu_mst_worker_end,accu_mst_offer,accu_mst_length
accu_mst_worker:
    .irp r,8,9,10,11
    sw      $\r,MST_SAVE+4*(\r-8)($zero)
    .endr
accu_mst_length:
    ori     $8,$zero,MST_BYTES-1
    ori     $10,$zero,0
    ori     $11,$zero,0x4000
    .rept MST_RUNWAY
    nop
    .endr
accu_mst_offer:
    nop                         /* RD_LEN / WR_LEN / dry. */
1:  mfc0    $9,$6
    addiu   $10,$10,1
    beqz    $9,2f
     addiu  $11,$11,-1
    bnez    $11,1b
     nop
2:  sw      $10,MST_RESULT($zero)
    sw      $9,MST_RESULT+4($zero)
    .irp r,8,9,10,11
    lw      $\r,MST_SAVE+4*(\r-8)($zero)
    .endr
    break   0
     nop
accu_mst_worker_end:
