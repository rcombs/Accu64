#include "rdp_mixed_tile_pairs_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.124.mixed_tile_pairs,"a",@progbits
    .balign 32
    .globl accu_ptp2_cpu
accu_ptp2_cpu:
    /* Position-independent sampler installed at a fixed cached address. */
    addiu   $sp,$sp,-8
    sd      $ra,0($sp)
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    ld      $ra,0($sp)
    b       .Lhot
     addiu  $sp,$sp,8

    .balign 32
.Lhot:
    lw      $a2,PTP2_RELEASE_VALUE($a0)
    lw      $a3,PTP2_AGE($a0)
    lw      $v0,PTP2_ADDRESS($a0)
    lw      $v1,PTP2_MASK($a0)
    lw      $t9,PTP2_VALUE($a0)
    lw      $a1,PTP2_CPU_SEED($a0)
    beqz    $a1,.Lalign
     move   $t0,$a1
    addiu   $t1,$t0,PTP2_CPU_LINES*PTP2_CPU_STRIDE
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,PTP2_CPU_STRIDE
    bne     $t0,$t1,1b
     nop
.Lalign:
    lw      $a1,PTP2_END($a0)
    lui     $t7,0xa440
    li      $t8,PTP2_EDGE_LIMIT
    mfc0    $t3,$9
    addu    $t8,$t8,$t3
    lw      $t6,16($t7)
.Lline:
    mfc0    $t0,$9
    lw      $t1,16($t7)
    mfc0    $t2,$9
    xori    $t4,$t6,PTP2_LINE-2
    xori    $t5,$t1,PTP2_LINE
    or      $t4,$t4,$t5
    andi    $t4,$t4,0x3ff
    beqz    $t4,.Ledge
     subu   $t4,$t2,$t8
    bgez    $t4,.Lreturn
     nop
    move    $t3,$t0
    b       .Lline
     move   $t6,$t1

.Ledge:
    sw      $t6,PTP2_EDGE+0($a0)
    sw      $t1,PTP2_EDGE+4($a0)
    sw      $t3,PTP2_EDGE+8($a0)
    sw      $t2,PTP2_EDGE+12($a0)
    addiu   $t3,$t2,PTP2_OFFER_AGE
    lui     $t4,0xa410
    lui     $t5,0xa404
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t3
    bltz    $t1,1b
     nop
    mfc0    $t0,$9
    sw      $a1,4($t4)
    sync
    mfc0    $t1,$9
    sw      $a2,16($t5)
    sync
    mfc0    $t2,$9
    sw      $t0,PTP2_OFFER+0($a0)
    sw      $t1,PTP2_OFFER+4($a0)
    sw      $t1,PTP2_RELEASE+0($a0)
    sw      $t2,PTP2_RELEASE+4($a0)
    addu    $a3,$a3,$t1
    li      $t8,PTP2_LIMIT
    addu    $t8,$t8,$t1
    lw      $t6,PTP2_CPU_SEED($a0)
    beqz    $t6,.Lno_train
     nop

    /* Both arms walk the same links. The trace stays in registers until
       after the final load. Record the actual opening and closing tags. */
    lw      $a2,PTP2_CPU_POINTER($a0)
    mfc0    $v0,$28
    mfc0    $v1,$29
    cache   0x05,0($a2)
    nop
    nop
    mfc0    $t3,$28
    mtc0    $v0,$28
    mtc0    $v1,$29
    sw      $t3,PTP2_CPU_OPEN_TAG($a0)
    addiu   $a1,$t1,PTP2_CPU_START
    ori     $t6,$zero,PTP2_CPU_LINES
.Lcpu_gate:
    mfc0    $v0,$9
    subu    $v1,$v0,$a1
    bltz    $v1,.Lcpu_gate
     nop
    mfc0    $t0,$9
    lw      $a2,0($a2)
    addu    $a2,$a2,$zero
    mfc0    $t2,$9
    xori    $v0,$t6,PTP2_CPU_LINES
    bnez    $v0,1f
     nop
    move    $t4,$t0
    move    $t5,$t2
1:  addiu   $t6,$t6,-1
    bnez    $t6,.Lcpu_gate
     addiu  $a1,$a1,PTP2_CPU_STEP
    sw      $t4,PTP2_CPU_FIRST+0($a0)
    sw      $t5,PTP2_CPU_FIRST+4($a0)
    sw      $t0,PTP2_CPU_LAST+0($a0)
    sw      $t2,PTP2_CPU_LAST+4($a0)
    sw      $a2,PTP2_CPU_POINTER($a0)
    mfc0    $v0,$28
    mfc0    $v1,$29
    cache   0x05,0($a2)
    nop
    nop
    mfc0    $t3,$28
    mtc0    $v0,$28
    mtc0    $v1,$29
    sw      $t3,PTP2_CPU_CLOSE_TAG($a0)
    lw      $v0,PTP2_ADDRESS($a0)
    lw      $v1,PTP2_MASK($a0)
.Lno_train:
    move    $t3,$t1
    move    $t4,$zero
    move    $t5,$t1
.Lgate:
    mfc0    $t0,$9
    subu    $t1,$t0,$a3
    bltz    $t1,.Lgate
     nop
    mfc0    $t0,$9
    lw      $t1,0($v0)
    mfc0    $t2,$9
    and     $t6,$t1,$v1
    beq     $t6,$t9,.Lsampled
     subu   $t6,$t2,$t8
    bgez    $t6,.Lsampled
     addiu  $a3,$a3,PTP2_POLL_STEP
    move    $t3,$t0
    move    $t4,$t1
    b       .Lgate
     move   $t5,$t2
.Lsampled:
    lw      $t6,16($t7)
    sw      $t3,PTP2_LAST+0($a0)
    sw      $t4,PTP2_LAST+4($a0)
    sw      $t5,PTP2_LAST+8($a0)
    sw      $t0,PTP2_SAMPLE+0($a0)
    sw      $t1,PTP2_SAMPLE+4($a0)
    sw      $t2,PTP2_SAMPLE+8($a0)
    sw      $t6,PTP2_BEAM($a0)
.Lreturn:
    jr      $ra
     nop
    .balign 32
.Lhot_end:
    .globl accu_ptp2_cpu_end
accu_ptp2_cpu_end:

    .balign 8
    .globl accu_ptp2_rsp
accu_ptp2_rsp:
    lw      $s0,PTP2_ENABLE($zero)
    ori     $s1,$zero,PTP2_DESCRIPTORS
    ori     $s2,$zero,0x400        /* SET_SIG0; advance two bits per round. */
    ori     $s3,$zero,PTP2_ROUNDS
    move    $s4,$zero             /* Completed read slots. */
    move    $s5,$zero             /* Completed write slots. */
    move    $s6,$zero             /* Sum of the last word of each read. */
.Lrequest:
    lw      $t0,0($s1)
    lw      $t1,4($s1)
    beqz    $t1,.Lround
     addiu  $s1,$s1,8
    bltz    $t1,.Lwrite
     ori    $t2,$zero,PTP2_LOCAL_READ
    beqz    $s0,.Lread_done
     addiu  $t3,$t1,-1
    mtc0    $t2,$0
    mtc0    $t0,$1
    mtc0    $t3,$2
1:  mfc0    $t3,$6
    bnez    $t3,1b
     nop
.Lread_done:
    addu    $t2,$t2,$t1
    lw      $t3,-4($t2)
    addiu   $s4,$s4,1
    b       .Lpace
     addu   $s6,$s6,$t3
.Lwrite:
    beqz    $s0,.Lwrite_done
     ori    $t2,$zero,PTP2_LOCAL_WRITE
    nor     $t3,$t1,$zero           /* ~(-bytes) = bytes - 1. */
    mtc0    $t2,$0
    mtc0    $t0,$1
    mtc0    $t3,$3
1:  mfc0    $t3,$6
    bnez    $t3,1b
     nop
.Lwrite_done:
    addiu   $s5,$s5,1
.Lpace:
    ori     $t2,$zero,PTP2_PACE
1:  bnez    $t2,1b
     addiu  $t2,$t2,-1
    b       .Lrequest
     nop
.Lround:
    mtc0    $s2,$4
    addiu   $s3,$s3,-1
    bnez    $s3,.Lrequest
     sll    $s2,$s2,2
    sw      $s4,PTP2_RD_COUNT($zero)
    sw      $s5,PTP2_WR_COUNT($zero)
    sw      $s6,PTP2_SUM($zero)
    break
     nop
    .globl accu_ptp2_rsp_end
accu_ptp2_rsp_end:
    .set pop
