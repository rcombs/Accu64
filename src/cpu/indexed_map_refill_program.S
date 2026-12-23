#include "indexed_map_refill_layout.h"
#include "count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.indexed_map_refill,"a",@progbits
    .balign 32
    .globl accu_imr_runner, accu_imr_runner_end

    .macro residency shift,base,offset
    andi    $t0,$a2,1<<\shift
    beqz    $t0,1f
     nop
    b       2f
     cache  0x14,\offset(\base)
1:  cache   0x10,\offset(\base)
2:
    .endm

    .macro read_tag base,offset,out
    cache   0x04,\offset(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\out($a0)
    .endm

    .macro tags out
    lui     $t1,%hi(IMR_RUNNER+IMR_CLOSE_OFF)
    addiu   $t1,$t1,%lo(IMR_RUNNER+IMR_CLOSE_OFF)
    read_tag $a1,0,\out
    read_tag $a1,32,\out+4
    read_tag $a1,64,\out+8
    read_tag $t1,0,\out+12
    .endm

accu_imr_runner:
    /* a0 is the fixed live record, a1 the three-line body, a2 the
       residency mask and a3 the nominal departure phase. */
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    lui     $t0,%hi(IMR_RUNNER)
    addiu   $t1,$t0,IMR_RUNNER_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t1,%hi(IMR_RUNNER+IMR_CLOSE_OFF)
    addiu   $t1,$t1,%lo(IMR_RUNNER+IMR_CLOSE_OFF)
    residency 0,$a1,0
    residency 1,$a1,32
    residency 2,$a1,64
    residency 3,$t1,0
    sync

    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,IMR_TAGLO($a0)
    sw      $t1,IMR_TAGHI($a0)
    tags    IMR_BEFORE
    lw      $t8,IMR_ORIGIN($a0)
    lw      $a2,IMR_HI($a0)
    lw      $s1,IMR_RESTORE_HI($a0)

    sru_refresh_poll
    sw      $v0,IMR_EDGE_LO($a0)
    sw      $t7,IMR_EDGE_HI($a0)
    beqz    $v1,.Lrestore
     nop
    addiu   $t7,$t7,IMR_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop

    /* The uncached load opens the first worker row without filling an
       instruction line. Keep its witness in a register until closure.
       The only ensuing memory requests are the selected I-cache fills. */
    lui     $t0,0x2000
    or      $t0,$t0,$a1
    lw      $s0,-IMR_PRIME_OFFSET($t0)
    lui     $t9,%hi(IMR_RUNNER+.Lphase_branch-accu_imr_runner)
    addiu   $t9,$t9,%lo(IMR_RUNNER+.Lphase_branch-accu_imr_runner)
    accu_count_phase_jump $t8

    .balign 32
    nop
    .rept 5
    nop
    .endr
.Lphase_branch:
    b       .Lopen
     nop

    /* The common gate selects the nominal slot eight clocks from the
       first read. Keep the actual delay-slot Count as a separate witness. */
    .balign 32
.Lopen:
    mfc0    $t5,$9
    lui     $t9,%hi(IMR_RUNNER+IMR_CLOSE_OFF)
    addiu   $t9,$t9,%lo(IMR_RUNNER+IMR_CLOSE_OFF)
    mfc0    $t6,$9
    nop
    nop
    nop
    jr      $a1
     mfc0   $t7,$9

    .org accu_imr_runner+IMR_CLOSE_OFF
.Lclose:
    /* Keep all closing samples on the first 16-byte beat, including
       when the return target is the cold line. */
    mfc0    $t0,$9
    mfc0    $t1,$9
    mfc0    $t2,$9
    nop
    lui     $a3,0xa470
    lw      $a3,16($a3)
    sw      $t0,IMR_CLOSE($a0)
    sw      $t1,IMR_CLOSE+4($a0)
    sw      $t2,IMR_CLOSE+8($a0)
    sw      $v0,IMR_ENTRY($a0)
    sw      $v1,IMR_ENTRY+4($a0)
    sw      $t8,IMR_ENTRY+8($a0)
    sw      $a2,IMR_LEAVE($a0)
    sw      $t3,IMR_LEAVE+4($a0)
    sw      $t4,IMR_LEAVE+8($a0)
    sw      $t5,IMR_OPEN($a0)
    sw      $t6,IMR_OPEN+4($a0)
    sw      $t7,IMR_OPEN+8($a0)
    sw      $a3,IMR_RI($a0)
    sw      $s0,IMR_PRIMED($a0)
    tags    IMR_AFTER
    ori     $t0,$zero,1
    sw      $t0,IMR_READY($a0)
.Lrestore:
    lw      $t0,IMR_TAGLO($a0)
    lw      $t1,IMR_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .org accu_imr_runner+IMR_RUNNER_BYTES
accu_imr_runner_end:

    .macro cp0 writes,reg,cp
    .if \writes
    mtc0    \reg,\cp
    .else
    nop
    .endif
    .endm

    /* The three bodies share 24 slots and are copied to the same PCs.
       VR4300 UM ch. 19, table 19-1 gives software hazard spacing.
       The last EntryLo write has three unused slots before TLBWI,
       and TLBWI has three unused slots before the EntryHi restore.
       KSEG0 fetches remain separate from the mapping being staged. */
    .macro body name,writes,insert
    .balign 32
    .globl \name
\name:
    mfc0    $v0,$9
    mfc0    $v1,$9
    mfc0    $t8,$9
    ori     $t0,$zero,IMR_SLOT
    ori     $t1,$zero,IMR_LO
    move    $t2,$a2
    cp0     \writes,$t0,$0
    cp0     \writes,$zero,$5

    cp0     \writes,$t2,$10
    cp0     \writes,$t1,$2
    cp0     \writes,$t1,$3
    nop
    nop
    nop
    .if \insert
    tlbwi
    .else
    nop
    .endif
    nop

    nop
    nop
    cp0     \writes,$s1,$10
    nop
    mfc0    $a2,$9
    mfc0    $t3,$9
    jr      $t9
     mfc0   $t4,$9
    .org \name+IMR_BODY_BYTES
    .endm

    body accu_imr_integer,0,0
    body accu_imr_cp0,1,0
    body accu_imr_tlbwi,1,1

    /* Single writes and pairs replace selected NOPs in this copy.
       The final write is at slot 18 or earlier. Keep an independent
       slot before MFC0 Count and four before the TagLo read, following
       the software spacing in the VR4300 UM ch. 19, Table 19-1. */
    .balign 32
    .globl accu_imr_issue
accu_imr_issue:
    mfc0    $v0,$9
    mfc0    $v1,$9
    mfc0    $t8,$9
    ori     $t0,$zero,0x6000
    xori    $t1,$a2,1
    move    $t2,$a2
    .rept   14
    nop
    .endr
    mfc0    $a2,$9
    mfc0    $t3,$9
    jr      $t9
     mfc0   $t4,$28
    .org accu_imr_issue+IMR_BODY_BYTES
    .set pop
