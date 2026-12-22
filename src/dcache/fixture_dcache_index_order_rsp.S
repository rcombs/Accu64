#define ACCU64_INDEX_RSP
#define index_order_work accu_dcache_index_rsp_work
#include "dcache_index_order_work.inc"

    .section .rodata.index_rsp,"a",@progbits
    .balign 8
    .globl index_rsp_program, index_rsp_offer, index_rsp_program_end
index_rsp_program:
    /* The issued/drained signal protocol mirrors the CPU-to-RSP refill probe.
       One short descriptor samples a single tagged qword. */
    lw      $8,0($0)
    lw      $9,4($0)
    ori     $10,$0,INDEX_RSP_LOCAL
    mtc0    $10,$0
    mtc0    $8,$1
    ori     $11,$0,7
    ori     $12,$0,0x400
    ori     $13,$0,0x1000
    beqz    $9,2f
     move   $14,$0
1:
    addiu   $9,$9,-1
    bnez    $9,1b
     nop
2:
index_rsp_offer:
    mtc0    $11,$2
    mtc0    $12,$4
    mfc0    $15,$6
    mfc0    $8,$1
    mfc0    $9,$2
    sw      $15,8($0)
    sw      $8,12($0)
    sw      $9,16($0)
3:
    beqz    $15,4f
     nop
    addiu   $14,$14,1
    mfc0    $15,$6
    b       3b
     nop
4:
    mtc0    $13,$4
    mfc0    $8,$0
    mfc0    $9,$1
    mfc0    $10,$2
    sw      $14,20($0)
    sw      $8,24($0)
    sw      $9,28($0)
    sw      $10,32($0)
    break   0
index_rsp_program_end:

    .section .rodata.index_rsp_cuts,"a",@progbits
    .balign 8
    .globl index_rsp_cut_tail, index_rsp_cut_slots, index_rsp_cut_end
index_rsp_cut_tail:
    /* Replace only instructions after RD_LEN. Preserve the original
       offer signal and the three original MFC0 positions. */
    mtc0    $12,$4
index_rsp_cut_slots:
    ori     $15,$zero,0x5a5a
    nop
    nop
    .rept 32
    nop
    .endr
    sw      $zero,8($zero)
    sw      $15,12($zero)
    mtc0    $13,$4
    mfc0    $8,$0
    mfc0    $9,$1
    mfc0    $10,$2
    sw      $8,24($zero)
    sw      $9,28($zero)
    sw      $10,32($zero)
    break   0
index_rsp_cut_end:

    .section .text.accu64.after_timing.index_rsp_cut_release,"ax",@progbits
    .balign 32
    .globl accu_index_rsp_cut_release
    .ent accu_index_rsp_cut_release
accu_index_rsp_cut_release:
    /* a0 = release bracket, a1 = adjacent Count pairs, a2 = CPU-clock shift. */
    la      $t0,.Lcut_anchor
    la      $t1,.Lcut_hot_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0xa404
    ori     $t1,$zero,INDEX_RSP_RELEASE
    la      $t2,.Lcut_start
    sll     $t3,$a2,2
    subu    $t2,$t2,$t3
    b       .Lcut_anchor
     nop
    .balign 32
.Lcut_anchor:
    mfc0    $t4,$9
    mfc0    $t5,$9
    jr      $t2
     nop
    .rept 5
    nop
    .endr
.Lcut_start:
    mfc0    $t6,$9
    mfc0    $t7,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t8,$9
    /* Keep the release stamps in registers through the DMA aperture.
       Even exporting the trace through KSEG1 would add CPU RDRAM traffic. */
2:  mfc0    $t9,$9
    subu    $t9,$t9,$t8
    sltiu   $t9,$t9,4096
    bnez    $t9,2b
     nop
    sw      $t6,0($a0)
    sw      $t8,4($a0)
    sw      $t4,0($a1)
    sw      $t5,4($a1)
    jr      $ra
     sw     $t7,8($a1)
    .balign 32
.Lcut_hot_end:
    .end accu_index_rsp_cut_release
