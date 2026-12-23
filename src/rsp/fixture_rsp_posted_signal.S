#include "rsp_posted_signal_layout.h"
#include "rsp_mi_store_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rsp_posted_signal_images,"a",@progbits
    .balign 32
    .globl pso_cpu, pso_release, pso_prefix, pso_signal, pso_cpu_end
    .globl pso_signal_value, pso_warm_end, pso_cpu_runway
    .globl pso_hot_branch, pso_hot
    .globl pso_s2_setup, pso_gate_end

    .macro triplet first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

pso_cpu:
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
    lui     $s1,0xa404
pso_s2_setup:
    lui     $s2,0xa440
    lw      $s3,PSO_RAM($s0)
    li      $s4,PSO_WIDTH
    li      $s5,PSO_STORE_WORD
pso_signal_value:
    ori     $s6,$zero,0x400
    ori     $s7,$zero,1
    lw      $a3,PSO_PHASE($s0)
    li      $t0,PSO_CODE
    addiu   $t0,$t0,.Lhot-pso_cpu
    li      $t1,PSO_CODE
pso_warm_end:
    addiu   $t1,$t1,.Lhot_end-pso_cpu
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t9,PSO_CODE
    addiu   $t9,$t9,.Lrunway-pso_cpu+20
pso_hot_branch:
    b       .Lhot
     nop
    .balign 32
.Lhot:
pso_hot:
    accu_count_phase_jump
pso_gate_end:
.Lrunway:
    .space  20,0
    b       .Lrelease
     nop
.Lrelease:
    /* Count increments every two CPU clocks (VR4300 UM §6.3.3).
       The final stamp of the triplet anchors CLEAR_HALT and the warm runway. */
    triplet $t0,$t1,$t2
pso_release:
    sw      $s7,16($s1)
    mfc0    $t3,$9
pso_cpu_runway:
    .space  144*4,0
    triplet $t4,$t5,$t6
pso_prefix:
    .space  PSO_PREFIX*4,0
pso_signal:
    /* The final SW stays immediately adjacent to its predecessor.
       Its CPU close is independent of the RSP's sampled status. */
    sw      $s6,16($s1)
    triplet $t7,$t8,$t9

    addiu   $a1,$t2,PSO_WAIT
1:  mfc0    $a2,$9
    subu    $a3,$a2,$a1
    bltz    $a3,1b
     nop
    sync
    sw      $t0,PSO_STAMPS+0($s0)
    sw      $t1,PSO_STAMPS+4($s0)
    sw      $t2,PSO_STAMPS+8($s0)
    sw      $t3,PSO_STAMPS+12($s0)
    sw      $t4,PSO_STAMPS+16($s0)
    sw      $t5,PSO_STAMPS+20($s0)
    sw      $t6,PSO_STAMPS+24($s0)
    sw      $t7,PSO_STAMPS+28($s0)
    sw      $t8,PSO_STAMPS+32($s0)
    sw      $t9,PSO_STAMPS+36($s0)
    sw      $a2,PSO_STAMPS+40($s0)
    sw      $v1,PSO_RI_EDGE+0($s0)
    sw      $v0,PSO_RI_EDGE+4($s0)
    sw      $a0,PSO_RI_EDGE+8($s0)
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
.Lhot_end:
pso_cpu_end:

    .globl pso_vi_store, pso_ram_store, pso_rsp, pso_rsp_end
pso_vi_store:
    sw      $s4,8($s2)
pso_ram_store:
    sw      $s5,0($s3)
    .balign 8
pso_rsp:
    /* RSP Programmer's Guide Tables 4-1 to 4-3. MFC0 reads RSP
       STATUS directly. Every read has the same local write and no branches. */
    sw      $8,PSO_SAVE($zero)
    ori     $8,$zero,PSO_BEGIN_WORD
    sw      $8,PSO_BEGIN($zero)
    .set    pso_sample_offset,PSO_SAMPLES
    .rept   PSO_SAMPLE_COUNT
    mfc0    $8,$4
    nop
    sw      $8,pso_sample_offset($zero)
    .set    pso_sample_offset,pso_sample_offset+4
    .endr
    ori     $8,$zero,PSO_END_WORD
    sw      $8,PSO_END($zero)
    lw      $8,PSO_SAVE($zero)
    nop
    break
     nop
pso_rsp_end:

    .globl mis_tail, mis_tail_end
mis_tail:
    /* The copied branch's delay slot holds the first return stamp.
       Retain its Count half without adding any device accesses. */
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    nop
    nop
    mfc0    $t9,$9
    addiu   $s7,$t2,PSO_WAIT
1:  mfc0    $s4,$9
    subu    $a3,$s4,$s7
    bltz    $a3,1b
     nop
    sync
    sw      $t0,PSO_STAMPS+0($s0)
    sw      $t1,PSO_STAMPS+4($s0)
    sw      $t2,PSO_STAMPS+8($s0)
    sw      $t3,PSO_STAMPS+12($s0)
    sw      $t4,PSO_STAMPS+16($s0)
    sw      $t5,PSO_STAMPS+20($s0)
    sw      $t6,PSO_STAMPS+24($s0)
    sw      $t7,PSO_STAMPS+28($s0)
    sw      $t8,PSO_STAMPS+32($s0)
    sw      $t9,PSO_STAMPS+36($s0)
    sw      $s4,PSO_STAMPS+40($s0)
    sw      $a0,MIS_OPEN($s0)
    sw      $a2,MIS_ISSUE($s0)
    sw      $v0,MIS_VALUE($s0)
    sw      $v1,MIS_RI_EDGE+0($s0)
    sw      $s5,MIS_RI_EDGE+4($s0)
    sw      $a1,MIS_RI_EDGE+8($s0)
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
mis_tail_end:

    /* The whole image is warm. Read RI only before releasing the RSP.
       Preserve an enclosing BANK edge and settle before the Count gate. */
    .macro pso_refresh_anchor low,high,word,settle,leave
    lui     $t0,0xa470
    lui     $t5,0x0001
    mfc0    $t2,$9
    lw      $t1,16($t0)
    addiu   $t3,$t2,10000
1:  move    \low,$t2
    mfc0    $t2,$9
    lw      \word,16($t0)
    xor     $t4,$t1,\word
    mfc0    \high,$9
    and     $t4,$t4,$t5
    bnez    $t4,2f
     subu   $t4,\high,$t3
    bltz    $t4,1b
     nop
    move    \word,$zero
2:
\settle:
    addiu   $t3,\high,MIS_ANCHOR_SETTLE
3:  mfc0    $t4,$9
    subu    $t4,$t4,$t3
    bltz    $t4,3b
     nop
\leave:
    b       \leave
     nop
    .endm

    .globl mis_anchor, mis_anchor_jump, mis_anchor_end
mis_anchor:
    pso_refresh_anchor $v1,$s5,$a1,.Lmis_settle,mis_anchor_jump
mis_anchor_end:

    .globl pso_anchor, pso_anchor_jump, pso_anchor_end
    .balign 32
pso_anchor:
    pso_refresh_anchor $v1,$v0,$a0,.Lpso_settle,pso_anchor_jump
    .balign 32
pso_anchor_end:
    .globl reciprocal_gate, reciprocal_gate_end
reciprocal_gate:
    accu_count_phase_jump $s2
reciprocal_gate_end:
    .set pop
