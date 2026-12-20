#include "rdp_load_pipe_short_layout.h"

    .section .text.accu64.after_scopes.final.3.rdp_load_pipe_short_program,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_rdp_short_tmem, accu_rdp_short_tmem_end
    .globl accu_rdp_short_tmem_offer, accu_rdp_short_tmem_read
    .globl accu_rdp_short_tmem_phase
    .globl accu_rdp_short_tmem_clock

/* a0: fixed plan, a1: sampled register, a2: mask, a3: expected value.
   Keep both BUSY edges in registers until the second transition or timeout. */
accu_rdp_short_tmem:
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    move    $v1,$ra
    /* The caller's retained pre-offer snapshot can evict this plan line.
       Give the three CLOCK stamps their cached line before timing. */
    bgezal  $zero,1f
     lw     $t3,SHORT_CLOCK($a0)
1:
    addiu   $v0,$ra,accu_rdp_short_tmem-1b
    addiu   $t0,$ra,accu_rdp_short_tmem_end-1b
    move    $ra,$v1
2:
    cache   0x14,0($v0)
    addiu   $v0,$v0,32
    bne     $v0,$t0,2b
     nop

    lw      $v0,SHORT_END($a0)
    lw      $t9,SHORT_AGE($a0)
    lw      $s2,SHORT_KIND($a0)
    lui     $t8,0xa410
    /* Read the free-running counter after warming the body, while
       the RDP is idle. Use the same baseline in every observer visit. */
accu_rdp_short_tmem_clock:
    mfc0    $t0,$9
    lw      $t1,16($t8)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,SHORT_CLOCK($a0)
    sw      $t1,SHORT_CLOCK+4($a0)
    sw      $t2,SHORT_CLOCK+8($a0)
    move    $s3,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
accu_rdp_short_tmem_phase:
    /* TMR1 patches the first padding slot to branch over two or
       four instructions. The END and tap PCs stay fixed. */
    .rept 6
    nop
    .endr
    .balign 32
accu_rdp_short_tmem_offer:
    mfc0    $s0,$9
    sw      $v0,4($t8)
    sync
    mfc0    $s1,$9
    bnez    $s2,.Lread
     addu   $t9,$t9,$s0
.Lwait:
    mfc0    $t8,$9
    subu    $v1,$t8,$t9
    bltz    $v1,.Lwait
     nop
    .balign 32
.Lread:
    mfc0    $t0,$9
accu_rdp_short_tmem_read:
    lw      $t1,0($a1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    beqz    $s2,.Lstore
     and    $t8,$t1,$a2
    beq     $t8,$a3,.Lseen
     subu   $t9,$t2,$s0
    move    $t3,$t0
    move    $t4,$t1
    move    $t5,$t2
    sltiu   $t9,$t9,SHORT_LIMIT
    bnez    $t9,.Lread
     nop
    move    $t0,$zero
    move    $t1,$zero
    b       .Lstore
     move   $t2,$zero
.Lseen:
    addiu   $t9,$zero,SHORT_BUSY
    bne     $s2,$t9,.Lstore
     nop
    move    $s4,$t3
    move    $s5,$t4
    move    $s6,$t5
    move    $s7,$t0
    move    $t6,$t1
    move    $t7,$t2
    move    $t3,$t0
    move    $t4,$t1
    move    $t5,$t2
    move    $a3,$zero
    addiu   $s2,$zero,SHORT_EDGE
    b       .Lread
     addiu  $s3,$zero,1
.Lstore:
    sw      $s0,SHORT_OFFER($a0)
    sw      $s1,SHORT_OFFER+4($a0)
    beqz    $s3,.Lfirst
     addiu  $v0,$a0,SHORT_FIRST
    sw      $s4,0($v0)
    sw      $s5,4($v0)
    sw      $s6,8($v0)
    sw      $s7,12($v0)
    sw      $t6,16($v0)
    sw      $t7,20($v0)
    addiu   $v0,$a0,SHORT_SECOND
.Lfirst:
    sw      $t3,0($v0)
    sw      $t4,4($v0)
    sw      $t5,8($v0)
    sw      $t0,12($v0)
    sw      $t1,16($v0)
    sw      $t2,20($v0)
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $s7,28($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .balign 32
accu_rdp_short_tmem_end:

    .section .text.accu64.after_scopes.final.9.rdp_short_refresh,"ax",@progbits
    .balign 32
    .globl accu_rdp_short_refresh, accu_rdp_short_refresh_end

/* Refresh-aligned probes branch here after the prefill and before the idle
   CLOCK read. The measured END body and observer keep their original PCs. */
accu_rdp_short_refresh:
    lui     $s4,0xa470
    lw      $s5,16($s4)
    mfc0    $s6,$9
    lui     $s7,1
.Lrefresh_poll:
    lw      $t6,16($s4)
    xor     $t7,$t6,$s5
    beq     $t7,$s7,.Lrefresh_edge
     mfc0   $t0,$9
    subu    $t7,$t0,$s6
    sltiu   $t7,$t7,32760
    bnez    $t7,.Lrefresh_poll
     nop
    b       .Lrefresh_return
     nop
.Lrefresh_edge:
    sw      $t0,SHORT_REFRESH_EDGE($a0)
    addiu   $t1,$t0,SHORT_REFRESH_AGE
.Lrefresh_gap:
    mfc0    $t0,$9
    subu    $t7,$t0,$t1
    bltz    $t7,.Lrefresh_gap
     nop
    lw      $t7,16($s4)
    bne     $t6,$t7,.Lrefresh_return
     nop
    sw      $t7,SHORT_REFRESH_PHASE($a0)
.Lrefresh_return:
    lw      $t2,SHORT_REFRESH_RESUME($a0)
    mfc0    $t0,$9
    jr      $t2
     lw     $t1,16($t8)
    .balign 32
accu_rdp_short_refresh_end:

    .section .rodata.accu64.after_scopes.final.45.rdp_fullsync_producer,"a",@progbits
    .balign 4
    .globl accu_rfo_worker, accu_rfo_worker_end, accu_rfo_pre, accu_rfo_end, accu_rfo_post, accu_rfo_break
accu_rfo_worker:
    lw      $1,0x20($0)
    ori     $2,$0,0x400
    ori     $3,$0,0x1000
    lui     $6,0x6b1d
    ori     $6,$6,0x88a7
accu_rfo_pre:
    mtc0    $2,$4
accu_rfo_end:
    mtc0    $1,$9
accu_rfo_post:
    mtc0    $3,$4
    .rept 20                        /* One of these slots can sample CURRENT or STATUS. */
    nop
    .endr
    sw      $6,0x28($0)
accu_rfo_break:
    break   0
    nop
accu_rfo_worker_end:

    .section .rodata.accu64.after_scopes.final.49.rdp_restart_offer,"a",@progbits
    .balign 4
    .globl accu_rdo_first, accu_rdo_first_end, accu_rdo_start, accu_rdo_first_break
accu_rdo_first:
    lw      $1,0x30($0)
    nop
accu_rdo_start:
    mtc0    $1,$8
    nop
accu_rdo_first_break:
    break   0
    nop
accu_rdo_first_end:
