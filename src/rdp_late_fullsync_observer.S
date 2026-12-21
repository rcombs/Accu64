#include "rdp_late_fullsync_observer.h"

    .set noreorder
    .set noat
    .section .rodata.rdp_late_fullsync_observer,"a",@progbits
    .balign 32
    .globl accu_rdp_late_fullsync_observer

/* a0: END, a1: fixed result record, a2: Count budget, a3: TileSync.
 * Keep the last negative sample for each edge in a register. All stores
 * during the poll go to preloaded lines in the fixed result record. */
accu_rdp_late_fullsync_observer:
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    move    $t8,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Llaunch-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $t0,$a1
    addiu   $t1,$a1,LDP_WORK_BYTES
3:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    sync
    b       .Llaunch
     move   $ra,$t8

    .macro record offset
    sw      $t3,\offset+0($a1)
    sw      $t4,\offset+4($a1)
    sw      $t5,\offset+8($a1)
    sw      $t6,\offset+12($a1)
    sw      $t7,\offset+16($a1)
    sw      $t8,\offset+20($a1)
    sw      $t9,\offset+24($a1)
    sw      $v1,\offset+28($a1)
    .endm

    .balign 32
.Llaunch:
    lui     $t0,0xa410
    lui     $t1,0xa430
    lui     $t2,0xa404
    /* Bracket a rising refresh BANK edge while DPC is idle. All RI
       reads finish before the measured END offer. */
    lui     $t3,0xa470
    lui     $t4,3
    mfc0    $s0,$9
    lw      $t5,16($t3)
    and     $t5,$t5,$t4
    lui     $t6,2
    and     $t7,$t5,$t6
    beqz    $t7,.Lno_refresh
     move   $s7,$s0
.Lrefresh:
    mfc0    $t7,$9
    lw      $t8,16($t3)
    mfc0    $t9,$9
    and     $t8,$t8,$t4
    and     $v0,$t8,$t6
    beqz    $v0,.Lno_refresh
     nop
    sltu    $v0,$t5,$t8
    bnez    $v0,.Ledge
     move   $t5,$t8
    subu    $v0,$t9,$s7
    ori     $v1,$zero,48000
    sltu    $v0,$v0,$v1
    bnez    $v0,.Lrefresh
     move   $s0,$t7
    b       .Lno_refresh
     nop
.Ledge:
    subu    $v0,$t9,$s0
    sltiu   $v0,$v0,129
    beqz    $v0,.Lno_refresh
     move   $s0,$t9
    addiu   $s7,$s0,LDP_REFRESH_AGE
    move    $s2,$zero
    move    $s3,$zero
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
.Loffer_wait:
    mfc0    $t7,$9
    subu    $v0,$t7,$s7
    bltz    $v0,.Loffer_wait
     nop
    mfc0    $t7,$9
    sw      $a0,4($t0)
    sync
    mfc0    $s1,$9
    sw      $s0,LDP_ORIGIN($a1)
    subu    $s4,$t7,$s0
    move    $s6,$s4
    sw      $s4,LDP_OFFER($a1)
    subu    $s1,$s1,$s0
    sw      $s1,LDP_OFFER+4($a1)
    addu    $s1,$s1,$a2
.Lpoll:
    mfc0    $t3,$9
    lw      $t5,8($t0)
    lw      $t6,4($t0)
    lw      $t7,12($t0)
    lw      $t8,8($t1)
    lw      $t9,16($t2)
    lw      $v1,28($t0)
    mfc0    $t4,$9
    subu    $t3,$t3,$s0
    bnez    $s2,.Lterminal
     subu   $t4,$t4,$s0
    record LDP_OPENING
    li      $s2,1
.Lterminal:
    bnez    $s3,.Lirq
     nop
    beq     $t5,$a0,.Lterminal_seen
     nop
    b       .Lirq
     move   $s4,$t3
.Lterminal_seen:
    move    $s3,$t4
    record LDP_TERMINAL
.Lirq:
    bnez    $s5,.Lnext
     andi   $v0,$t8,0x20
    bnez    $v0,.Lirq_seen
     nop
    b       .Lnext
     move   $s6,$t3
.Lirq_seen:
    move    $s5,$t4
    record LDP_FIRST_DP
.Lnext:
    bnez    $a3,.Lbudget
     nop
    sltu    $v0,$zero,$s3
    sltu    $s7,$zero,$s5
    and     $v0,$v0,$s7
    bnez    $v0,.Lfinish
     nop
.Lbudget:
    sltu    $v0,$t3,$s1
    beqz    $v0,.Lfinish
     addu   $s7,$t4,$s0
    addiu   $s7,$s7,LDP_POLL_GAP
.Lwait:
    mfc0    $v0,$9
    subu    $v0,$v0,$s7
    bltz    $v0,.Lwait
     nop
    b       .Lpoll
     nop
.Lfinish:
    record LDP_SETTLED
    sw      $s4,LDP_FETCHED($a1)
    sw      $s3,LDP_FETCHED+4($a1)
    sw      $s6,LDP_IRQ($a1)
    sw      $s5,LDP_IRQ+4($a1)
    b       .Lrestore
     li     $v0,1
.Lno_refresh:
    move    $v0,$zero
.Lrestore:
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
.Lend:
    .org accu_rdp_late_fullsync_observer+LDP_OBSERVER_BYTES
