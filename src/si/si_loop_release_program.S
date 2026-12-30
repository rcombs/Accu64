#include "si_loop_release_layout.h"
#include "si_word_edges_layout.h"
#include "si_target_supply_layout.h"
#include "si_guarded_offer_layout.h"
#include "si_direct_lw_history_layout.h"
#include "si_serial_phase.inc"
#include "si_pxs_history.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_loop_release,"a",@progbits
    .balign 32
    .macro sul_tags offset
    li      $t0,SUL_LINE
    cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    cache   0x04,32($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    sw      $t1,\offset($a0)
    sw      $t2,\offset+4($a0)
    .endm

    .macro slr_call name, competition, supply=0, context=0
    .globl \name, \name\()_end
\name:
    .if \context
    daddiu  $sp,$sp,-96
    sd      $gp,80($sp)
    sd      $fp,88($sp)
    .else
    daddiu  $sp,$sp,-80
    .endif
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    .if \supply
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    .endif
    li      $t0,SLR_CALLER
    addiu   $t1,$t0,\name\()_end-\name
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $t0,SLR_WORKER($a0)
    li      $t1,SLR_CACHED
    bne     $t0,$t1,.Lsettle\@
    .if \context
    .globl scx_cached_size
scx_cached_size:
    .elseif \supply
    .globl sul_cached_size
sul_cached_size:
    .elseif !\competition
    .globl slr_cached_size
slr_cached_size:
    .endif
     addiu  $t1,$t0,slr_worker_end-slr_worker
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

.Lsettle\@:
    .if \supply
    /* Both supply lines use indices disjoint from this caller and the
       observer. Only the selected line is invalidated before BANK. */
    li      $t0,SUL_LINE
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    lw      $t1,SUL_STATE($a0)
    beqz    $t1,2f
     addiu  $t1,$t1,-1
    sll     $t1,$t1,5
    addu    $t0,$t0,$t1
    cache   0x10,0($t0)
2:  sul_tags SUL_TAG_BEFORE
    .endif
    /* Let prior direct reads, restoration and IRQ acknowledgement settle.
       This read-only BANK bracket never pauses automatic refresh. */
    mfc0    $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,8192
    bnez    $t0,1b
     nop
    sru_refresh_poll
    beqz    $v1,.Lfailed\@
     move   $s1,$t7
    move    $s0,$v0
    lw      $s2,16($t9)
    .if \context
    lw      $t5,SCX_SHIFT($a0)
    addiu   $t5,$t5,160
    .endif
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    .if \context
    sltu    $t0,$t0,$t5
    .else
    sltiu   $t0,$t0,160
    .endif
    bnez    $t0,1b
     nop

    li      $a1,SLR_PIF
    li      $s7,SLR_STATUS
    lw      $a2,SLR_TAG($a0)
    lw      $a3,SLR_TRAIN($a0)
    lw      $s6,SLR_AGE($a0)
    lw      $t9,SLR_WORKER($a0)
    lw      $t2,SLR_STAGGER($a0)
    lw      $k1,SLR_OLD($a0)
    .if \competition
    lw      $k0,SLW_PRIMER($a0)
    lw      $t3,SLW_COMMAND($a0)
    .endif
    li      $t8,SLR_ITER_BASE
    sync
    /* Same dependent data-word reference and Count taps as #559.
       VR4300 User's Manual §§6.3.3 and 12.5.4. */
    .if \context
    si_count_taps $gp,$fp,$t6
    .endif
    lw      $t7,8($a1)
    or      $t7,$t7,$zero
    si_count_taps $s3,$s4,$s5
    .if \context
    /* Preserve both anchor tap differences in one saved register. */
    subu    $fp,$fp,$gp
    subu    $t6,$t6,$gp
    sll     $t6,$t6,8
    or      $fp,$fp,$t6
    .endif
    subu    $t1,$s4,$s3
    addiu   $t1,$t1,-1
    addu    $t1,$t1,$t2
    srl     $v0,$t1,1
    addu    $v0,$v0,$s6
    addu    $v0,$v0,$s3
    .if \competition
    /* Prime first, then issue SP_STATUS from a separate gate.
       Keep both release brackets in registers until the SI
       worker's final observation. */
    move    $t5,$v0
    andi    $t6,$t1,1
    addiu   $v0,$t5,-SLW_PRIME_LEAD
    bal     .Lgate\@
     move   $v1,$t6
    lw      $t2,0($k0)
    or      $t2,$t2,$zero
    addiu   $v0,$t5,-SLW_RELEASE_LEAD
    bal     .Lgate\@
     move   $v1,$t6
    lui     $t2,0xa404
    mfc0    $s6,$9
    sw      $t3,16($t2)
    mfc0    $k0,$9
    move    $v0,$t5
    bal     .Lgate\@
     move   $v1,$t6
    .else
    bal     .Lgate\@
     andi   $v1,$t1,1
    .endif
    jalr    $t9
     addiu  $v1,$t8,3

    sw      $s0,SLR_EDGE_LO($a0)
    sw      $s1,SLR_EDGE_HI($a0)
    sw      $s2,SLR_BANK($a0)
    si_save_count SLR_REFERENCE,$s3,$s4,$s5
    sw      $t7,SLR_MARKER($a0)
    sw      $t0,SLR_OFFER($a0)
    sw      $t3,SLR_AFTER_OFFER($a0)
    sw      $t4,SLR_IDLE($a0)
    sw      $t5,SLR_REPLY_OPEN($a0)
    sw      $t6,SLR_REPLY_CLOSE($a0)
    sw      $t1,SLR_LAST_STATUS($a0)
    li      $t0,SLR_ITER_BASE
    subu    $t8,$t8,$t0
    sw      $t8,SLR_POLLS($a0)
    sw      $v0,SLR_VALUE($a0)
    .if \supply
    sul_tags SUL_TAG_AFTER
    .endif
    .if \context
    sw      $gp,SCX_ANCHOR_OPEN($a0)
    sw      $fp,SCX_ANCHOR_TAPS($a0)
    .endif
    .if \competition
    sw      $s6,SLW_RELEASE_LO($a0)
    sw      $k0,SLW_RELEASE_HI($a0)
    .endif
    b       .Lreturn\@
     move   $v0,$zero
.Lgate\@:
    si_gate_count .Lfailed\@
.Lfailed\@:
    ori     $v0,$zero,1
.Lreturn\@:
    .if \supply
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    .endif
    ld      $s7,64($sp)
    ld      $s6,56($sp)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    .if \context
    ld      $gp,80($sp)
    ld      $fp,88($sp)
    jr      $ra
     daddiu $sp,$sp,96
    .else
    jr      $ra
     daddiu $sp,$sp,80
    .endif
    .balign 32
\name\()_end:
    .endm

    slr_call slr_caller,0
    slr_call slw_caller,1
    slr_call sul_caller,0,1
    slr_call scx_caller,0,1,1

    .globl slr_worker, slr_worker_end, slr_store, slr_short_branch, slr_poll
    .globl slr_poll_branch, slr_fixed_branch, slr_reply, slr_read, slr_move, slr_zero
slr_worker:
    mfc0    $t0,$9
slr_store:
    sw      $a2,4($a1)
slr_short_branch:
    nop
    nop
    nop
    nop
    b       slr_poll
     mfc0   $t3,$9
    .balign 32
slr_poll:
    lw      $t1,0($s7)
    andi    $t2,$t1,2
slr_poll_branch:
    bnez    $t2,slr_poll
     /* Signed overflow gives the guarded runner a bounded failure path
        without a fifth opcode, even if SI never releases IO_BUSY. */
     addi   $t8,$t8,1
    mfc0    $t4,$9
    jr      $a3
     nop
    .rept SLR_RUNWAY
    nop
    .endr
slr_reply:
    mfc0    $t5,$9
slr_read:
    lw      $v0,4($a1)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    jr      $ra
     nop
    .balign 32
slr_worker_end:

slr_fixed_branch:
    bne     $t8,$v1,slr_fixed_branch
     nop
slr_move:
    move    $v0,$k1
slr_zero:
    move    $t1,$zero

    .balign 32
    .globl slp_worker, slp_worker_end, slp_store, slp_poll, slp_mask
    .globl slp_branch, slp_reply, slp_read, slp_cut
    .globl slp_skip, slp_copy_open, slp_status, slp_mi
    .globl slp_cached, slp_cached_store, slp_cached_end
slp_worker:
    mfc0    $t0,$9
slp_store:
    sw      $a2,4($a1)
    move    $t1,$zero
    move    $t2,$zero
slp_poll:
    lw      $t1,0($s7)
slp_mask:
    andi    $t2,$t1,2
slp_branch:
    bnez    $t2,slp_poll
     /* Count each issue without a fifth opcode. Signed overflow
        returns a bounded fault through the guarded test runner. */
     addi   $t8,$t8,1
    mfc0    $t4,$9
    move    $t3,$t0
    jr      $a3
     nop
    .rept SLR_RUNWAY
    nop
    .endr
slp_reply:
    mfc0    $t5,$9
slp_read:
    lw      $v0,4($a1)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    jr      $ra
     nop
    .balign 32
slp_worker_end:

slp_cut:
    mfc0    $v0,$9
slp_skip:
    jr      $a3
     nop
slp_copy_open:
    move    $t3,$t0
slp_status:
    lw      $v0,0($s7)
slp_mi:
    /* The PIF base is fixed, so the independent MI tap uses a
       preloaded address in k1 instead of adding a timed MMIO setup. */
    lw      $v0,0($k1)

    .balign 32
slp_cached:
    /* The cached offer leaves through the same two IMEM instructions
       as the IMEM offer. Both then use the same poll and reply PCs.
       VR4300 UM §§3.2.3 and 12.5.4. */
    li      $t2,SLR_IMEM+8
    mfc0    $t0,$9
    jr      $t2
slp_cached_store:
     sw     $a2,4($a1)
slp_cached_end:

    .balign 32
    .globl swe_worker, swe_end, swe_store, swe_observe, swe_read
    .globl swe_status, swe_mi, swe_sham, swe_cut
    /* Both workers share the same store PC, epoch gates, and observer. */
    .macro swe_image name, routes, supply=0, guarded=0
\name\()_worker:
    .if \guarded
    b       .Lswe_offer\@
     move   $t8,$ra
    .else
    b       .Lswe_prior\@
     nop
    .endif
    /* Preserve the cached SLP2 SW PC and its IMEM target at +8. */
.Lswe_offer\@:
    mfc0    $t0,$9
    .if \routes
\name\()_jump:
    .endif
    jr      $t2
\name\()_store:
     sw     $a2,4($a1)
    .if \routes
\name\()_after_jump:
    nop
     nop
    .endif

.Lswe_prior\@:
    move    $t8,$ra
    mfc0    $t3,$9
    lw      $t9,8($a1)
    or      $t9,$t9,$zero
    mfc0    $t4,$9
    .if \supply
    li      $t2,SUL_ENTRY
    .elseif \routes
\name\()_target:
    lui     $t2,(SLR_IMEM+8)>>16
    ori     $t2,$t2,(SLR_IMEM+8)&0xffff
    .else
    li      $t2,SLR_IMEM+8
    .endif
    subu    $v1,$s4,$s3
    addiu   $v1,$v1,-1
    addu    $v1,$v1,$a3
    srl     $v0,$v1,1
    addu    $v0,$v0,$s3
    li      $a3,SLR_CACHED
    addiu   $a3,$a3,\name\()_observe-\name\()_worker
    bal     .Lswe_gate\@
     andi   $v1,$v1,1
    b       .Lswe_offer\@
     nop

\name\()_observe:
    /* The two target instructions after SW redirect here without any
       SI or MI access. Both gates are based on the original serial
       reference, regardless of when the movable prior read returned.
       VR4300 User's Manual §§6.3.3 and 12.5.4. */
    move    $t2,$t0
    subu    $v1,$s4,$s3
    addiu   $v1,$v1,-1
    addu    $v1,$v1,$k1
    srl     $v0,$v1,1
    addu    $v0,$v0,$s3
    .if \supply && !\guarded
    .globl sul_observer_base
sul_observer_base:
    .elseif \guarded
gso_observer_base:
    .endif
    lui     $k1,0xa430
    bal     .Lswe_gate\@
     andi   $v1,$v1,1
    si_count_taps $t5,$v1,$k0
\name\()_read:
    lw      $v0,4($a1)
    or      $v0,$v0,$zero
    si_count_taps $t6,$a1,$a3
    /* This is the first data-memory traffic since the anchor LW. */
    sw      $t9,SWE_PRIOR_VALUE($a0)
    sw      $a2,SWE_STORE_CUT($a0)
    sw      $v1,SWE_OPEN_MIDDLE($a0)
    sw      $k0,SWE_OPEN_LAST($a0)
    sw      $a1,SWE_CLOSE_MIDDLE($a0)
    sw      $a3,SWE_CLOSE_LAST($a0)
    .if \supply
    sw      $s6,SUL_TARGET_STAMPS($a0)
    sw      $s7,SUL_TARGET_STAMPS+4($a0)
    .endif
    .if \guarded
    /* Keep the first observer bracket in t5/t6 and its payload in
       v0. Four independent word reads follow within a serial word
       of the preceding close. The live trace was warmed in full. */
    .globl gso_recovery
gso_recovery:
    nop
     nop
    li      $a1,SLR_PIF
    addiu   $s6,$a0,GSO_RECOVERY
    addiu   $s7,$a0,GSO_TRACE_BYTES
.Lgso_read\@:
    si_count_taps $t1,$a2,$k0
    lw      $v1,4($a1)
    or      $v1,$v1,$zero
    si_count_taps $t3,$t4,$a3
    sw      $t1,0($s6)
    sw      $a2,4($s6)
    sw      $k0,8($s6)
    sw      $t3,12($s6)
    sw      $t4,16($s6)
    sw      $a3,20($s6)
    sw      $v1,24($s6)
    addiu   $s6,$s6,GSO_READ_BYTES
    bne     $s6,$s7,.Lgso_read\@
     nop
    .globl gso_skip_recovery
gso_skip_recovery:
    .endif
    move    $t0,$t2
    b       .Lswe_return\@
     move   $t1,$zero
.Lswe_gate\@:
    si_gate_count .Lswe_late\@
.Lswe_late\@:
    ori     $t1,$zero,1
    sw      $t1,SWE_LATE($a0)
.Lswe_return\@:
    move    $ra,$t8
    li      $t8,SLR_ITER_BASE
    jr      $ra
     nop
    .if \routes && !\supply
\name\()_cached_target:
    move    $t1,$zero
    move    $t2,$zero
    jr      $a3
     nop
    .endif
    .balign 32
\name\()_end:
    .endm
    swe_image swe, 0

    .balign 32
    .globl rsc_worker, rsc_end, rsc_store, rsc_read
    .globl rsc_jump, rsc_after_jump, rsc_target, rsc_cached_target
    swe_image rsc, 1

    .globl sul_worker, sul_end, sul_store, sul_read, sul_jump, sul_after_jump
    swe_image sul, 1, 1
    .globl gso_worker, gso_end, gso_store, gso_read, gso_jump, gso_after_jump, gso_observe
    .globl gso_observer_base
    swe_image gso, 1, 1, 1

#include "si_guarded_offer_caller.inc"

    .globl sul_target_image, sul_target_image_end, sul_status
sul_target_image:
    /* Word seven is identical in all three cache states. The Count
       reads witness the stalled pipeline, including stalls before a
       read retires. They cannot individually date the refill beats. */
    .space 28,0
    mfc0    $s6,$9
    mfc0    $s7,$9
    jr      $a3
     nop
    .balign 32
sul_target_image_end:
sul_status:
    lw      $v0,24($k1)

swe_status:
    lw      $v0,0($s7)
swe_mi:
    lw      $v0,8($k1)
swe_sham:
    move    $v0,$zero
swe_cut:
    mfc0    $a2,$9

    .balign 32
    .globl slw_rsp, slw_rsp_argument, slw_rsp_offer, slw_rsp_break, slw_rsp_end
    .globl slw_rsp_commands, slw_witness_load, slw_rsp_branch, slw_rsp_tap, slw_rsp_taps, slw_rsp_marker
slw_rsp:
    .rept SLW_RSP_SLED
    nop
    .endr
slw_rsp_argument:
    lw      $8,SLW_RSP_ARGUMENT($zero)
slw_rsp_offer:
    nop
slw_rsp_branch:
    b       slw_rsp_marker
     nop
    .rept SLW_RSP_POST_SLED
    nop
    .endr
slw_rsp_tap:
    lw      $10,SLW_RSP_DATA($zero)
    sw      $10,SLW_RSP_SAMPLE($zero)
slw_rsp_marker:
    ori     $9,$zero,SLW_RSP_TAG
    sw      $9,SLW_RSP_MARKER($zero)
slw_rsp_break:
    break
     nop
slw_rsp_end:
slw_rsp_commands:
    nop
    mtc0    $8,$9             /* DPC_END with a staged equal START. */
    mtc0    $8,$2             /* SP_RD_LEN, one qword. */
slw_rsp_taps:
    lw      $10,SLW_RSP_DATA($zero)
    mfc0    $10,$6            /* SP_DMA_BUSY on an independent visit. */
slw_witness_load:
    lw      $v0,0($k1)

    .globl slw_save_gprs, slw_restore_gprs
slw_save_gprs:
    sw      $8,SLW_RSP_GPRS($zero)
    sw      $9,SLW_RSP_GPRS+4($zero)
    sw      $10,SLW_RSP_GPRS+8($zero)
    break
     nop
slw_restore_gprs:
    lw      $8,SLW_RSP_GPRS($zero)
    lw      $9,SLW_RSP_GPRS+4($zero)
    lw      $10,SLW_RSP_GPRS+8($zero)
    break
     nop

    .set pop
