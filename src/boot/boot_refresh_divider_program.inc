#include "accu64_boot_ipl3.h"
#include "sru_refresh_poll.inc"

    .set noreorder
    .set noat
#include "boot_auto_boundary_program.inc"
    .section .rodata.accu_boot_divider,"a",@progbits
    .balign 32
    .globl bdl_reset_image, bdl_reset_end, bdl_reset_write, bdl_count_opcode, bdl_enable_image, bdl_copy_image
bdl_reset_image:
    /* Both timer cuts execute at the same uncached IMEM PC. The first
       two write Compare. The third substitutes Count in the same slot.
       Fetch two complete pairs before opening the first Count read. */
    nop
    nop
    nop
    nop
    mfc0    $t0,$9
    mfc0    $t1,$9
bdl_reset_write:
    mtc0    $zero,$11
    mfc0    $t2,$9
    mfc0    $t3,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    jr      $ra
     nop
bdl_count_opcode:
    mtc0    $zero,$9

    .org bdl_reset_image + 0x40
bdl_enable_image:
    lui     $t0,0xa470
    mfc0    $t1,$9
    sw      $a1,16($t0)
    mfc0    $t2,$9
    lw      $t3,16($t0)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    sw      $t1,0($a0)
    sw      $t2,4($a0)
    sw      $t3,8($a0)
    sw      $t4,12($a0)
    jr      $ra
     nop

bdl_copy_image:
    /* Fetch no instructions from the cartridge during these PI reads. */
1:  lw      $t0,0($a1)
    sw      $t0,0($a0)
    addiu   $a2,$a2,-4
    addiu   $a1,$a1,4
    bnez    $a2,1b
     addiu  $a0,$a0,4
    sync
    jr      $ra
     nop
bdl_reset_end:
    /* A dedicated image extent leaves the adjacent IMEM trace untouched. */
    .org bdl_reset_image + ACCU_IPL3_DIVIDER_MANUAL_IMEM - ACCU_IPL3_DIVIDER_RESET

#include "ri_horizontal_marker.inc"

#ifdef ACCU64_BOOT_CACHE_DRAIN
    .balign 32
    .globl brt_pad, brt_pad_end
brt_pad:
    mfc0    $t0,$9
    move    $t2,$zero
1:  addiu   $t2,$t2,1
    addiu   $t3,$t3,3
    addiu   $t4,$t4,5
    addiu   $t5,$t5,7
    addiu   $a1,$a1,-1
    bnez    $a1,1b
     nop
    mfc0    $t1,$9
    sw      $t0,0($a0)
    jr      $ra
     sw     $t1,4($a0)
    /* The RI-enable visit temporarily reuses only the retired timer leaf. */
    .org brt_pad + 0x40
brt_pad_end:

    .balign 32
    .globl brt_sample, brt_sample_end, brt_bank, brt_alloc, brt_load
brt_sample:
    .macro brt_wait goal
1:  mfc0    $t0,$9
    subu    $t0,$t0,\goal
    bltz    $t0,1b
     nop
    .endm

    .macro brt_read open, word, close
    mfc0    \open,$9
    lw      \word,16($t9)
    or      \word,\word,$zero
    mfc0    \close,$9
    .endm

brt_bank:
    lui     $t9,0xa470
    lui     $v0,0x0001
    brt_wait $a1
    brt_read $t0,$t1,$t2
    sw      $t0,0($a0)
    sw      $t2,4($a0)
    sw      $t1,8($a0)
    addiu   $a0,$a0,12
    addiu   $a2,$t2,8192
    ori     $a3,$zero,2
1:  brt_read $t3,$t4,$t5
    xor     $t6,$t4,$t1
    and     $t6,$t6,$v0
    bnez    $t6,2f
     subu   $t7,$t5,$a2
    move    $t0,$t3
    move    $t1,$t4
    bltz    $t7,1b
     move   $t2,$t5
    jr      $ra
     move   $v0,$zero
2:  sw      $t0,0($a0)
    sw      $t2,4($a0)
    sw      $t1,8($a0)
    sw      $t3,12($a0)
    sw      $t5,16($a0)
    sw      $t4,20($a0)
    move    $t0,$t3
    move    $t1,$t4
    move    $t2,$t5
    addiu   $a3,$a3,-1
    bnez    $a3,1b
     addiu  $a0,$a0,24
    jr      $ra
     ori    $v0,$zero,1

brt_alloc:
    ori     $t2,$zero,8
    ori     $t3,$zero,0
    move    $t4,$zero
    brt_wait $a1
    mfc0    $t0,$9
1:
brt_load:
    lw      $t4,0($a2)
    addiu   $a2,$a2,16
    addu    $t3,$t3,$t4
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     nop
    mfc0    $t1,$9
    sw      $t0,8($a0)
    sw      $t1,12($a0)
    jr      $ra
     sw     $t3,16($a0)
brt_sample_end:
    .org brt_sample + 0x200
#endif

    .macro marker_image image,end,groups
    ri_horizontal_marker \image,\end,\groups,ACCU_IPL3_DIVIDER_NOMINAL,ACCU_IPL3_DIVIDER_MARKS,ACCU_IPL3_DIVIDER_STRIDE,ACCU_IPL3_DIVIDER_SPAN
    .endm

    marker_image bdl_marker_image,bdl_marker_end,ACCU_IPL3_DIVIDER_GROUPS
#ifdef ACCU64_BOOT_CACHE_DRAIN
    marker_image blh_bank_image,blh_bank_end,1
#endif

    .macro budget_wait_image image, end, preclear
    .globl \image, \end
\image:
    /* Same fixed count/half taps in both arms. Each extra loop trip is
       two CPU clocks (VR4300 UM §6.3.3). No loads or stores in the gap. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
1:  bnez    $a1,1b
     addiu  $a1,$a1,-1
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    .if \preclear
    nop
    nop
    mfc0    $t4,$9             /* Fixed landing tap, before any access. */
    nop
    nop
    mfc0    $t5,$9
    sw      $t4,0($a2)
    sw      $t5,4($a2)
    .endif
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    jr      $ra
     nop
    .balign 32
\end:
    .endm

    budget_wait_image boot_budget_wait_image,boot_budget_wait_end,0
    budget_wait_image boot_preclear_wait_image,boot_preclear_wait_end,1

    marker_image boot_preclear_image,boot_preclear_end,ACCU_IPL3_PRECLEAR_GROUPS
    .org boot_preclear_image + ACCU_IPL3_BUDGET_WAIT_CODE - ACCU_IPL3_PRECLEAR_CODE

    /* Both leaves execute directly from uncached cartridge ROM. Match
       the PI page offset and every slot except the two inner reads.
       The Count halves are unknown (VR4300 User's Manual §6.3.3).
       Hold all four stamps in registers until after the final tap. */
    .macro prepare_image name, taps
    .balign 512
    .globl \name
    .type \name, @function
\name:
    mfc0    $t3,$9
    li      $t0,ACCU_IPL3_DIVIDER_IMEM
    addu    $t1,$t0,$a2
1:  sw      $zero,0($t0)
    addiu   $t0,$t0,4
    bne     $t0,$t1,1b
     nop
    li      $t0,ACCU_IPL3_DIVIDER_IMEM
    sw      $a0,4($t0)
    sw      $a1,16($t0)
    .if \taps
    mfc0    $t4,$9
    .else
    or      $t4,$zero,$zero
    .endif
    lui     $t0,0xa440
    li      $t1,ACCU_IPL3_BUDGET_VI_IMEM
    lw      $t2,0($t0)
    sw      $t2,0($t1)
    lw      $t2,24($t0)
    sw      $t2,4($t1)
    lw      $t2,28($t0)
    sw      $t2,8($t1)
    lw      $t2,32($t0)
    sw      $t2,12($t1)
    .if \taps
    mfc0    $t5,$9
    .else
    or      $t5,$zero,$zero
    .endif
    lui     $t0,%hi(bdl_reset_image)
    addiu   $t0,$t0,%lo(bdl_reset_image)
    li      $t1,ACCU_IPL3_DIVIDER_RESET
    or      $a2,$zero,$zero
2:  beq     $a2,$a3,3f
     addu   $t2,$t0,$a2
    lw      $t2,0($t2)
    addu    $a1,$t1,$a2
    sw      $t2,0($a1)
    b       2b
     addiu  $a2,$a2,4
3:
    sync
    mfc0    $t6,$9
    li      $t1,ACCU_IPL3_PREPARE_IMEM + ACCU_IPL3_PREPARE_STAMPS
    sw      $t3,0($t1)
    sw      $t4,4($t1)
    sw      $t5,8($t1)
    jr      $ra
     sw     $t6,12($t1)
    .size \name, .-\name
    .endm

    .section .rodata.accu_boot_prepare,"a",@progbits
    prepare_image boot_prepare_taps,1
    prepare_image boot_prepare_sham,0

#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "boot_horizontal_epoch_program.inc"
#include "boot_compare_horizontal_program.inc"
#include "boot_preenable_train_program.inc"
#endif
