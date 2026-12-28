#include "pif_sp_store_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.accu64.after_scopes.final.182.pif_sp_store,"a",@progbits
    .balign 32
    .globl pws_image, pws_end, pws_first, pws_store, pws_slots, pws_drain, pws_ops
    .globl pws_open_pad, pws_position_open, pws_position_open_end
    .globl pws_warm_limit, pws_line_age, pws_ri_log, pws_anchor
    .globl pws_rehearse, pws_delay_jump, pws_delay, pws_rehearse_end, pws_rehearse_ops
    .globl pws_si_mask, pws_default_si_mask
    .globl pws_gap_select, pws_pre_store, pws_pre_store_end, pws_cut_ops
    .globl pws_store_value, pws_reg_ops
    .globl pws_line_start, pws_reg_edge, pws_reg_edge_end, pws_reg_warm
    .globl pwr_prepare, pwr_restore, pwr_close, pwr_save_first, pwr_save_second
    .globl pwr_load_plan, pwr_prime, pwr_prime_op, pwr_wait, pwr_save, pwr_end, pwr_ops
    .globl pwr_prime_jump, pwr_anchor_delay_end, pwr_short_delay_end, pwr_dense_end

pws_image:
    /* a0: live trace, a1: final locked ROM word, a2: SP scratch,
       a3: two-clock delay iterations. Warm before acquiring either
       physical reference. All slots through the close are pinned. */
    daddiu  $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
pwr_prepare:
    lw      $s6,PWS_ODD($a0)
pws_store_value:
    li      $s7,PWS_STORE_VALUE
    li      $t0,PRR_CODE
pws_warm_limit:
    addiu   $t1,$t0,pws_end-pws_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $s3,0xa480
    lui     $s4,0xa430
    li      $s5,PRR_PIF_RAM
    lw      $s0,24($s3)
    lw      $s1,8($s4)
    mfc0    $s2,$9
pws_si_mask:
    andi    $t0,$s0,0x100b
    andi    $t1,$s1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lpws_restore
     ori    $t2,$zero,PRR_QUIET
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t0,$t0,$t2
    bnez    $t0,1b
     nop

    /* Follow an actual horizontal edge with both VI windows empty.
       Start sufficiently far from it to exclude its service effect.
       RI stays enabled; bracket both RI reads inside one line period. */
pws_line_start:
    lui     $t0,0xa440
    li      $t1,PWS_LINE_TRIES
    mfc0    $t2,$9
    lw      $t3,16($t0)
.Lpws_line:
    mfc0    $t4,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    addiu   $t1,$t1,-1
    beqz    $t1,.Lpws_restore
     addiu  $t7,$t3,2
    bne     $t5,$t7,.Lpws_next
     addiu  $t7,$t5,-64
    sltiu   $t7,$t7,417
    beqz    $t7,.Lpws_next
     subu   $t7,$t6,$t2
    sltiu   $t7,$t7,PWS_LINE_BRACKET+1
    bnez    $t7,.Lpws_edge
     nop
.Lpws_next:
    move    $t3,$t5
    b       .Lpws_line
     move   $t2,$t4
.Lpws_edge:
pws_line_edge:
    sw      $t2,PWS_LINE($a0)
    sw      $t6,PWS_LINE+4($a0)
pws_line_age:
    addiu   $t6,$t6,PWS_LINE_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,1b
     nop
    lui     $t0,0xa470
    mfc0    $t1,$9
    lw      $t2,16($t0)
pws_ri_log:
    sw      $t1,PWS_RI_START($a0)
    sw      $t2,PWS_RI_BEFORE($a0)

    /* As in PRR1, the final PIF RAM word is a read-only service
       anchor. VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. */
pws_anchor:
    prr_taps $t0,$t1,$t2
    lw      $t3,0($s5)
    or      $t3,$t3,$zero
    prr_taps $t4,$t5,$t6
pws_gap_select:
    beqz    $s6,.Lpws_gap
     nop
    nop
.Lpws_gap:
    bnez    $a3,.Lpws_gap
     addiu  $a3,$a3,-1
pws_open_pad:
    nop
    prr_taps $t7,$t8,$t9
pws_first:
    lw      $v0,-4($a1)
pws_store:
    nop
pws_slots:
    .space  4*PWS_GAP_SLOTS,0
    or      $s5,$v0,$v1
pws_drain:
    nop
pwr_close:
    prr_taps $a1,$a2,$at

    /* Save only zero/nonzero witnesses for the locked ROM. Observers
       start after the close and cannot supply the dependent result. */
    lui     $s6,0xa470
    lw      $a3,16($s6)
    mfc0    $s6,$9
    sw      $a3,PWS_RI_AFTER($a0)
    sw      $s6,PWS_RI_END($a0)
    prr_save PRR_ANCHOR_OPEN,$t0,$t1,$t2
    prr_save PRR_ANCHOR_CLOSE,$t4,$t5,$t6
    prr_save PRR_OPEN,$t7,$t8,$t9
    prr_save PRR_CLOSE,$a1,$a2,$at
    sw      $t3,PRR_ANCHOR_VALUE($a0)
pwr_save_first:
    sltu    $v0,$zero,$v0
pwr_save_second:
    sltu    $v1,$zero,$v1
    sltu    $s5,$zero,$s5
    sw      $s5,PRR_FIRST_USE($a0)
    sw      $v0,PRR_FIRST_VALUE($a0)
    sw      $v1,PRR_SECOND_VALUE($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PRR_POST_STATUS($a0)
    sw      $t1,PRR_POST_MI($a0)
    sw      $t2,PRR_POST_COUNT($a0)
.Lpws_restore:
pwr_restore:
    sw      $s0,PRR_PRE_STATUS($a0)
    sw      $s1,PRR_PRE_MI($a0)
    sw      $s2,PRR_QUIET_START($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     daddiu $sp,$sp,64
    .balign 32
pws_end:
pws_ops:
    lw      $v1,0($a1)
    sw      $s7,0($a2)

    /* Fixed-pair visits move the opening stamps one opcode earlier.
       The vacated slot holds NOP or SW immediately before the first
       LW. Both demand PCs and the close stay fixed. VR4300 UM §4.9
       permits a posted uncached store to outlive its issue slot. */
pws_position_open:
    prr_taps $t7,$t8,$t9
    nop
pws_position_open_end:

    /* The residue scope replaces the two RI log stores with a jump
       here and moves those stores with it. The scanline value and
       rehearsal Count halves are saved before the original SI anchor.
       Enter a suffix of the NOPs, then return to the same anchor PC.
       Console stamps include both jump redirects in the fixed runway. */
pws_rehearse:
    sw      $t1,PWS_RI_START($a0)
    sw      $t2,PWS_RI_BEFORE($a0)
    sw      $t5,PRR_SECOND_USE($a0)
    prr_taps $t4,$t7,$t8
    prr_save PWS_REHEARSAL_OPEN,$t4,$t7,$t8
pws_delay_jump:
    nop
    nop
pws_delay:
    .space 4*PWS_REHEARSAL_SLOTS,0
    .word   0x08000000 | (((PRR_CODE + pws_anchor - pws_image) >> 2) & 0x03ffffff)
     nop
    .balign 32
pws_rehearse_end:
pws_rehearse_ops:
    addiu   $t1,$t0,pws_rehearse_end-pws_image
    addiu   $t6,$t6,PWS_LATE_LINE_AGE
pws_default_si_mask:
    andi    $t0,$s0,0x1003

    /* This phase-zero path keeps two slots between the opening
       triplet and first LW. Its branch stays within the copied loop. */
pws_pre_store:
    nop
    nop
1:  bnez    $a3,1b
     addiu  $a3,$a3,-1
    prr_taps $t7,$t8,$t9
    nop
    nop
pws_pre_store_end:
pws_cut_ops:
    ori     $s6,$zero,0x21
    ori     $a3,$zero,0x22
pws_reg_ops:
    lw      $s7,PWS_REG_STORE_VALUE($a0)
    nop

    /* The extra code is copied and warmed only for the row scopes.
       Absolute jumps use the original copied image's address. */
    .macro pwr_jump target
    .word   0x08000000 | (((PRR_CODE + \target - pws_image) >> 2) & 0x03ffffff)
    .endm
pwr_load_plan:
    lw      $s6,PWS_ODD($a0)
    pwr_jump pwr_prepare+8
     lw     $v0,PWR_PRIME_ADDRESS($a0)
pwr_prime:
    sw      $t1,PWS_RI_START($a0)
    sw      $t2,PWS_RI_BEFORE($a0)
    sw      $t5,PRR_SECOND_USE($a0)
    lw      $k1,-4($a2)
    or      $k1,$k1,$zero
pwr_prime_op:
    lw      $k0,0($v0)
    or      $k0,$k0,$zero
    sync
pwr_prime_jump:
    pwr_jump pws_anchor
     nop
pwr_wait:
1:  bnez    $a3,1b
     addiu  $a3,$a3,-1
    nop
    pwr_jump pws_slots+4*(PWS_GAP_SLOTS-1)
     nop
pwr_save:
    sw      $s0,PRR_PRE_STATUS($a0)
    sw      $s1,PRR_PRE_MI($a0)
    sw      $k1,PWR_BASE_WORD($a0)
    pwr_jump pwr_restore+8
     sw     $k0,PWR_PRIME_WORD($a0)
    .balign 32
pwr_end:
    /* Enter these NOP runs at the selected slot. The timed loads
       and the RI observation retain their original addresses. */
    .space 4*5,0
pwr_anchor_delay_end:
    pwr_jump pws_anchor
     nop
    .space 4*6,0
pwr_short_delay_end:
    pwr_jump pws_slots+4*(PWS_GAP_SLOTS-1)
     nop
    .org pws_image + PRR_CODE_BYTES
pwr_dense_end:
pwr_ops:
    sw      $s7,0($v0)
    lw      $v0,0($a2)
    move    $v1,$zero
    ori     $a3,$zero,0
    move    $k0,$s7
    lw      $v1,4($a2)

    /* The stopped-VI image appends this after the rehearsal and
       redirects the VI_CURRENT poll. BANK is read outside the aperture. */
pws_reg_edge:
    sru_refresh_poll 2048
    bnez    $v1,1f
     move   $t2,$v0
    pwr_jump pwr_restore
     nop
1:  move    $t6,$t7
    pwr_jump pws_line_edge
     lui    $t5,1
pws_reg_edge_end:
pws_reg_warm:
    addiu   $t1,$t0,((pws_rehearse_end-pws_image+pws_reg_edge_end-pws_reg_edge+31)&~31)
