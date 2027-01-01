#include "rcp_command_spacing_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rcp_command_spacing_images,"a",@progbits
    .balign 32
    .globl rcs_cpu, rcs_cpu_end, rcs_cpu_load, rcs_cpu_release, rcs_cpu_seed
    .globl rcs_cpu_warm_end, rcs_cpu_runway_select, rcs_cpu_late, rcs_cpu_late_end
    .globl rcs_cpu_terminal, rcs_cpu_settle
rcs_cpu:
    sd      $s0,RCS_SAVE($a0)
    sd      $s1,RCS_SAVE+8($a0)
    sd      $s2,RCS_SAVE+16($a0)
    sd      $s3,RCS_SAVE+24($a0)
    sd      $s4,RCS_SAVE+32($a0)
    sd      $s5,RCS_SAVE+40($a0)
    sd      $s6,RCS_SAVE+48($a0)
    sd      $s7,RCS_SAVE+56($a0)
    li      $t0,RCS_CPU
rcs_cpu_warm_end:
    addiu   $t1,$t0,rcs_cpu_end-rcs_cpu
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $at,RCS_ORIGIN($a0)
    lw      $s7,RCS_ADVANCE($a0)
    lui     $t7,0xa470
    lui     $t6,1
    mfc0    $t9,$9
    sync

    /* Bracket a low-to-high bank transition, then leave RI alone until
       the RSP and RDP have had time to retire. */
2:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,.Ltimeout
     sll    $t4,$t2,15
    bltz    $t4,2b
     nop
3:  move    $s0,$t0
    move    $s2,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,.Ltimeout
     sll    $t4,$t2,15
    bgez    $t4,3b
     nop
    move    $s1,$t1
    move    $s3,$t2
4:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    sltiu   $t0,$t0,768
    bnez    $t0,4b
     nop
    mfc0    $s4,$9
    lw      $s6,0($a1)
    or      $s6,$s6,$zero
    mfc0    $s5,$9

    /* Gate release and choose the CPU witness's delay before the
       aperture. All hot-path state stays in registers through BREAK. */
    lui     $a1,0xa404
    ori     $t8,$zero,1
    sll     $s7,$s7,2
    li      $t9,RCS_CPU
    addiu   $t9,$t9,.Lrelease_gate-rcs_cpu
    accu_count_phase_jump $at
    .rept 5
    nop
    .endr
.Lrelease_gate:
    b       .Lrelease_open
     nop
.Lrelease_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    nop
rcs_cpu_release:
    sw      $t8,16($a1)
    sync
    mfc0    $v0,$9
rcs_cpu_runway_select:
    li      $a1,RCS_CPU
    addiu   $a1,$a1,.Lrunway-rcs_cpu
    addu    $a1,$a1,$s7
    jr      $a1
rcs_cpu_seed:
     move   $v1,$zero
.Lrunway:
    .rept RCS_PAD
    nop
    .endr
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    bnezl   $a2,5f
rcs_cpu_load:
     lw     $v1,0($a2)
5:  or      $v1,$v1,$zero
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    /* Cause is internal to the CPU. Observe the terminal BREAK without
       sending a bus command. Account for the preceding Cause/Count pair. */
rcs_cpu_terminal:
    mfc0    $a1,$9
6:  mfc0    $a2,$13
    nop
    mfc0    $a3,$9
    andi    $a2,$a2,0x400
    bnez    $a2,7f
     subu   $t9,$a3,$t2
    sltiu   $t9,$t9,2048
    bnez    $t9,6b
     move   $a1,$a3
    move    $a3,$zero
7:
rcs_cpu_settle:
    mfc0    $t9,$9
    subu    $t9,$t9,$t2
    sltiu   $t9,$t9,768
    bnez    $t9,7b
     nop

    sw      $s0,RCS_EDGE($a0)
    sw      $s1,RCS_EDGE+4($a0)
    sw      $s2,RCS_RI($a0)
    sw      $s3,RCS_RI+4($a0)
    sw      $s4,RCS_PRIME($a0)
    sw      $s5,RCS_PRIME+4($a0)
    sw      $s6,RCS_PRIME+8($a0)
    sw      $t0,RCS_RELEASE($a0)
    sw      $t1,RCS_RELEASE+4($a0)
    sw      $t2,RCS_RELEASE+8($a0)
    sw      $v0,RCS_RELEASED($a0)
    sw      $t3,RCS_ACCESS($a0)
    sw      $t4,RCS_ACCESS+4($a0)
    sw      $t5,RCS_ACCESS+8($a0)
    sw      $t6,RCS_ACCESS+12($a0)
    sw      $t7,RCS_ACCESS+16($a0)
    sw      $t8,RCS_ACCESS+20($a0)
    sw      $v1,RCS_VALUE($a0)
    addiu   $a1,$a1,-2
    sw      $a1,RCS_IRQ($a0)
    sw      $a3,RCS_IRQ+4($a0)
    b       .Lreturn
     move   $v0,$zero
.Ltimeout:
    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,RCS_SAVE($a0)
    ld      $s1,RCS_SAVE+8($a0)
    ld      $s2,RCS_SAVE+16($a0)
    ld      $s3,RCS_SAVE+24($a0)
    ld      $s4,RCS_SAVE+32($a0)
    ld      $s5,RCS_SAVE+40($a0)
    ld      $s6,RCS_SAVE+48($a0)
    ld      $s7,RCS_SAVE+56($a0)
    jr      $ra
     nop
    .balign 32
rcs_cpu_end:

    /* The successor test appends this runway to the copied image. It
       returns to the same access stamps and branch-likely load PC. */
rcs_cpu_late:
    .rept RCS_LATE_PAD
    nop
    .endr
    li      $a1,RCS_CPU
    addiu   $a1,$a1,.Lrunway-rcs_cpu
    addu    $a1,$a1,$s7
    jr      $a1
     move   $v1,$zero
    .balign 32
rcs_cpu_late_end:

    .balign 32
    .globl rcs_rsp, rcs_rsp_break, rcs_rsp_end
    .globl rcs_rsp_prepared
    .globl rcs_dma_read, rcs_dma_write, rcs_dp_end, rcs_head, rcs_busy, rcs_current, rcs_end
rcs_rsp:
    sw      $8,RCS_RSP_SAVE($zero)
    sw      $9,RCS_RSP_SAVE+4($zero)
    sw      $10,RCS_RSP_SAVE+8($zero)
    lw      $8,RCS_LENGTH($zero)
    lw      $9,RCS_END($zero)
    ori     $10,$zero,RCS_UNTAPPED
rcs_rsp_prepared:
    .org rcs_rsp+4*RCS_RUN
    sw      $10,RCS_OBSERVED($zero)
    lw      $8,RCS_RSP_SAVE($zero)
    lw      $9,RCS_RSP_SAVE+4($zero)
    lw      $10,RCS_RSP_SAVE+8($zero)
rcs_rsp_break:
    break
     nop
rcs_rsp_end:
rcs_dma_read:
    mtc0    $8,$2
rcs_dma_write:
    mtc0    $8,$3
rcs_dp_end:
    mtc0    $9,$9
rcs_head:
    lw      $10,RCS_LOCAL($zero)
rcs_busy:
    mfc0    $10,$6
rcs_current:
    mfc0    $10,$10
rcs_end:
    mfc0    $10,$9
    .set pop

#include "cbus_late_contender_layout.h"
    .set push
    .set noreorder
    .set noat
    .section .rodata.cbus_late_contender_images,"a",@progbits
    .balign 8
    .globl lcc_rsp, lcc_rsp_break, lcc_rsp_end, lcc_ops
lcc_rsp:
    sw      $8,LCC_RSP_SAVE($zero)
    sw      $9,LCC_RSP_SAVE+4($zero)
    sw      $10,LCC_RSP_SAVE+8($zero)
    sw      $11,LCC_RSP_SAVE+12($zero)
    sw      $12,LCC_RSP_SAVE+16($zero)
    lw      $8,LCC_RSP_OWNER_LEN($zero)
    lw      $9,LCC_RSP_NEXT_LEN($zero)
    ori     $10,$zero,LCC_RSP_NEXT
    li      $11,LCC_SOURCE
    ori     $12,$zero,LCC_UNTAPPED
    .org lcc_rsp+4*LCC_END_SLOT
    sw      $12,LCC_RSP_RESULT($zero)
    lw      $8,LCC_RSP_SAVE($zero)
    lw      $9,LCC_RSP_SAVE+4($zero)
    lw      $10,LCC_RSP_SAVE+8($zero)
    lw      $11,LCC_RSP_SAVE+12($zero)
    lw      $12,LCC_RSP_SAVE+16($zero)
lcc_rsp_break:
    break
     nop
lcc_rsp_end:
lcc_ops:
    mtc0    $8,$2               /* Incumbent SP_RD_LEN. */
    mtc0    $10,$0              /* Follower SP_MEM_ADDR. */
    mtc0    $11,$1              /* Follower SP_DRAM_ADDR. */
    mtc0    $9,$2               /* Follower SP_RD_LEN. */
    lw      $12,LCC_RSP_OWNER($zero)
    lw      $12,LCC_RSP_NEXT($zero)
    mfc0    $12,$5              /* SP_DMA_FULL. */
    mfc0    $12,$6              /* SP_DMA_BUSY. */
    .set pop
