#include "pi_read_source_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.pi_read_source,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl prc_image, prc_end, prc_offer, prc_cpu_read, prc_pad_end, prc_rd_len, prc_wr_len
    .globl prca_warm_size, prca_setup_slot, prca_setup, prca_hot_slot, prca_preload, prca_alias
    .globl prca_irq_read, prca_irq_mask, prca_cause_read, prca_cause_mask
    .globl prcc_runway, prcc_late, prcc_length, prcc_irq_limit
prc_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    lw      $s1,PRC_PAD($s0)
    lw      $s2,PRC_PHASE($s0)
    lw      $s3,PRC_IRQ_ONLY($s0)

    li      $t0,PRC_CODE
prca_warm_size:
    addiu   $t1,$t0,.Loriginal_end-prc_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    sru_refresh_poll 4096
    sw      $v0,PRC_EDGE($s0)
    sw      $t7,PRC_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addiu  $s4,$t7,PRC_GATE

    /* Prime the CPU's row after the last scratch writes. No sample
       writes, status or beam polls follow before the tested access. */
prca_setup_slot:
    li      $t8,0xa0000000 | PRC_CPU
    lw      $k1,4($t8)
    lui     $a0,0xa460
    ori     $a1,$zero,7
    move    $a3,$s2
2:  mfc0    $t0,$9
    subu    $t0,$t0,$s4
    bltz    $t0,2b
     nop
    li      $t9,PRC_CODE
    addiu   $t9,$t9,.Lphase_pad-prc_image+20
    accu_count_phase_jump
.Lphase_pad:
    .space  20,0
    b       .Lopen
     nop

    .balign 32
.Lopen:
    /* VR4300 UM §6.3.3. The opening triplet witnesses the actual
       half-Count. The length store is a posted offer to PI. */
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $s6,$9
prc_offer:
    nop                         /* Patched only to one of the two length stores below. */
    mfc0    $s7,$9
    bnez    $s3,.Lirq
     nop
prcc_runway:
    jr      $s1
     nop

    .space  PRC_MAX_PAD*4,0
prc_pad_end:
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
prc_cpu_read:
    lw      $k0,0($t8)
    or      $k0,$k0,$zero
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    b       .Lpublish
     nop

.Lirq:
    /* A separate visit observes raw MI.PI without the RDRAM load,
       so an early completion can be bracketed before the CPU tap. */
    lui     $t8,0xa430
    move    $v0,$s6
prcc_irq_limit:
    addiu   $a3,$s6,PRC_IRQ_CAP
3:  mfc0    $a1,$9
prca_irq_read:
    lw      $a2,8($t8)
    mfc0    $v1,$9
prca_irq_mask:
    andi    $a0,$a2,16
    bnez    $a0,4f
     subu   $t0,$v1,$a3
    bltz    $t0,3b
     move   $v0,$a1
4:  sw      $v0,PRC_IRQ($s0)
    sw      $v1,PRC_IRQ+4($s0)
    sw      $a2,PRC_PENDING($s0)
    b       .Lclosed
     nop

.Lpublish:
    sw      $t4,PRC_TAP($s0)
    sw      $t5,PRC_TAP+4($s0)
    sw      $t6,PRC_TAP+8($s0)
    sw      $t7,PRC_TAP+12($s0)
    sw      $t8,PRC_TAP+16($s0)
    sw      $t9,PRC_TAP+20($s0)
    sw      $k0,PRC_WORD($s0)
.Lclosed:
    sw      $t2,PRC_OFFER($s0)
    sw      $t3,PRC_OFFER+4($s0)
    sw      $s6,PRC_OFFER+8($s0)
    sw      $s7,PRC_OFFER+12($s0)
    sw      $k1,PRC_PRIME($s0)
    ori     $t0,$zero,1
    sw      $t0,PRC_DONE($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64

    .balign 32
.Loriginal_end:
    /* The admission profiles branch here after the RI anchor stores.
       Invalidate the clean demand line for every treatment. Only the
       hot arm preloads it. Establish the RDRAM row with the same
       uncached neighbor read after all setup accesses. */
prca_setup:
    li      $t8,0x80000000 | PRC_CPU
    cache   0x11,0($t8)
    sync
prca_hot_slot:
    nop
    lw      $k0,PRA_ORIGIN($s0)
    li      $t8,0xa0000000 | PRC_CPU
    lw      $k1,4($t8)
prca_alias:
    lui     $t8,(0xa0000000 | PRC_CPU) >> 16
    ori     $t8,$t8,PRC_CPU & 0xffff
    lui     $a0,0xa460
prcc_length:
    ori     $a1,$zero,7
    move    $a3,$s2
.Ladmission_wait:
    mfc0    $t0,$9
    subu    $t0,$t0,$s4
    bltz    $t0,.Ladmission_wait
     nop
    li      $t9,PRC_CODE
    addiu   $t9,$t9,.Lphase_pad-prc_image+20
    accu_count_phase_jump $k0

    /* For a later chunk, take the coarse Count wait off the timed
       runway. Use the very same warm NOPs and LW for the final opening.
       As in PTM1, include the offer half when translating a requested
       interval in CPU clocks to the target Count and half. */
prcc_late:
    subu    $t7,$t3,$t2
    addiu   $t7,$t7,-1
    addu    $s1,$s1,$t7
    andi    $s5,$s1,1
    srl     $a2,$s1,1
    addu    $a2,$a2,$s6
    addiu   $t7,$a2,-24
    li      $t9,PRC_CODE
    addiu   $t9,$t9,prc_pad_end-prc_image
.Lchunk_wait:
    mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,.Lchunk_wait
     nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    subu    $t4,$t5,$t4
    ori     $t6,$zero,2
    subu    $t4,$t6,$t4
    subu    $t5,$a2,$t5
    sll     $t5,$t5,1
    addu    $t5,$t5,$s5
    subu    $t5,$t5,$t4
    addiu   $t5,$t5,-24
    sltiu   $t0,$t5,64
    beqz    $t0,.Lreturn
     sll    $t5,$t5,2
    subu    $t9,$t9,$t5
    jr      $t9
     nop

    .balign 32
prc_end:
prc_rd_len:
    sw      $a1,8($a0)
prc_wr_len:
    sw      $a1,12($a0)
prca_preload:
    lw      $s5,0($t8)
prca_cause_read:
    mfc0    $a2,$13
prca_cause_mask:
    andi    $a0,$a2,0x400
    .set pop
