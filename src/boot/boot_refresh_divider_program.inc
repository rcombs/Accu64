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

    .balign 16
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

    .macro gate deadline, temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\deadline
    bltz    \temp,1b
     nop
    .endm

    .macro marker_image image, end, groups
    .balign 32
    .globl \image, \end
\image:
    addiu   $sp,$sp,-48
    sw      $ra,0($sp)
    sw      $s0,4($sp)
    sw      $s1,8($sp)
    sw      $s2,12($sp)
    sw      $s3,16($sp)
    sw      $s4,20($sp)
    sw      $s5,24($sp)
    sw      $s7,28($sp)
    sw      $k0,32($sp)
    sw      $k1,36($sp)
    move    $s0,$a0                    /* Record destination in IMEM. */
    move    $s1,$a1                    /* Anchor and terminal stamp. */
    move    $s2,$zero                  /* Completed marker count. */
    sru_refresh_poll 2048,0
    beqz    $v1,.Lbdl_return\@
     move   $s7,$t9
    sw      $v0,0($s1)
    sw      $t7,4($s1)
    sw      $t4,8($s1)
    subu    $s3,$t7,$v0
    srl     $s3,$s3,1
    addu    $s3,$s3,$v0
    addiu   $s3,$s3,ACCU_IPL3_DIVIDER_NOMINAL
    move    $s4,$zero

.Lbdl_marker\@:
    /* Three far quiet shots identify all raw Count residues. The dense
       shots advance in four-Count increments across the RI aperture. */
    sltiu   $t0,$s4,3
    bnez    $t0,1f
     addiu  $s5,$s4,-98
    sll     $s5,$s4,2
    addiu   $s5,$s5,-44
    /* Leave more clearance at the outside shots across the sparse
       spans. Interior shots keep consecutive four-Count spacing. */
    ori     $t0,$zero,3
    bne     $s4,$t0,2f
     ori    $t0,$zero,ACCU_IPL3_DIVIDER_MARKS-1
    addiu   $s5,$s5,-8
2:  bne     $s4,$t0,1f
     nop
    addiu   $s5,$s5,8
1:  addu    $v0,$s3,$s5
    addiu   $t8,$s3,-220
    gate    $t8,$t0
    mfc0    $k0,$9
    lw      $k1,16($s7)
    or      $k1,$k1,$zero
    addiu   $t8,$v0,-56
    gate    $t8,$t0
    /* Use the same one-clock delay calculation as the ROS1 sampler.
       Count half zero names the first opening stamp. */
    bal     .Lbdl_exact\@
     nop

    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    nop
    lw      $t2,16($s7)
    or      $t2,$t2,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9

    addiu   $t8,$s3,220
    gate    $t8,$t5
    mfc0    $t5,$9
    lw      $t6,16($s7)
    or      $t6,$t6,$zero
    sw      $k0,0($s0)
    sw      $k1,4($s0)
    sw      $t0,8($s0)
    sw      $t1,12($s0)
    sw      $t2,16($s0)
    sw      $t3,20($s0)
    sw      $t4,24($s0)
    sw      $t5,28($s0)
    sw      $t6,32($s0)
    sync

    addiu   $s2,$s2,1
    addiu   $s0,$s0,ACCU_IPL3_DIVIDER_STRIDE
    addiu   $s4,$s4,1
    ori     $t0,$zero,\groups*ACCU_IPL3_DIVIDER_MARKS
    beq     $s2,$t0,.Lbdl_finish\@
     addiu  $s3,$s3,ACCU_IPL3_DIVIDER_NOMINAL
    ori     $t0,$zero,ACCU_IPL3_DIVIDER_MARKS
    bne     $s4,$t0,.Lbdl_marker\@
     nop
    li      $t0,(ACCU_IPL3_DIVIDER_SPAN-ACCU_IPL3_DIVIDER_MARKS)*ACCU_IPL3_DIVIDER_NOMINAL
    addu    $s3,$s3,$t0
    b       .Lbdl_marker\@
     move   $s4,$zero

.Lbdl_finish\@:
    mfc0    $t0,$9
    sw      $t0,12($s1)
.Lbdl_return\@:
    move    $v0,$s2
    lw      $ra,0($sp)
    lw      $s0,4($sp)
    lw      $s1,8($sp)
    lw      $s2,12($sp)
    lw      $s3,16($sp)
    lw      $s4,20($sp)
    lw      $s5,24($sp)
    lw      $s7,28($sp)
    lw      $k0,32($sp)
    lw      $k1,36($sp)
    jr      $ra
     addiu  $sp,$sp,48

    /* The first tap to the instruction after return takes 21 clocks
       plus the selected delay. The caller enters at least 50 Count early. */
.Lbdl_exact\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    nop                                /* The desired opening half is zero. */
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lbdl_finish\@
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
    .balign 32
\end:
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
