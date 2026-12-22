#include "vi_h_start_edge_layout.h"
#include "../../tests/dcache_zero_phase/layout.h"
#include "dcache/dcache_zero_ring_step.inc"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.vi_h_start_edge,"a",@progbits
    .balign 32
    .globl accu_h_start_edge_code, accu_h_start_edge_code_end, accu_h_start_edge_write
    .globl accu_h_start_edge_load, accu_h_start_edge_dispatch, accu_h_start_edge_tap
    .globl accu_h_start_edge_return, accu_h_start_edge_sample
/* The input and output use one cache-aligned record. During the short
 * write-to-load interval all measurements stay in registers. */
accu_h_start_edge_code:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lwarm-1b
    addiu   $t1,$ra,accu_h_start_edge_code_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Lwarm
     nop

    .macro wait_clock limit
1:  mfc0    $t0,$9
    subu    $t1,$t0,\limit
    bltz    $t1,1b
     nop
    .endm

    .macro beam_edge offset, record=$s0, failure=.Lreturn
    mfc0    $t0,$9
    move    $t2,$t0
    lw      $t1,16($s1)
    li      $t9,H_EDGE_POLL_LIMIT
1:  mfc0    $t3,$9
    lw      $t4,16($s1)
    andi    $t5,$t4,0x3fe
    bne     $t5,$s2,2f
     andi   $t5,$t1,0x3fe
    addiu   $t5,$t5,2
    beq     $t5,$s2,3f
     nop
2:  move    $t1,$t4
    subu    $t5,$t3,$t0
    sltu    $t5,$t5,$t9
    bnez    $t5,1b
     move   $t2,$t3
    b       \failure
     addiu  $v0,$zero,1
3:  mfc0    $s7,$9
    sw      $t2,\offset(\record)
    sw      $s7,\offset+4(\record)
    sw      $t1,\offset+8(\record)
    sw      $t4,\offset+12(\record)
    .endm

    .balign 32
.Lwarm:
    move    $s0,$a0
    lui     $s1,0xa440
    lw      $s2,H_EDGE_LINE($s0)
    lw      $s3,H_EDGE_VALUE($s0)
    lw      $s4,H_EDGE_WRITE_AGE($s0)
    lw      $s5,H_EDGE_PROBE_AGE($s0)
    lw      $s6,H_EDGE_KIND($s0)
    lw      $a0,H_EDGE_RING($s0)
    /* Cache the fixed output lines before the beam anchor. */
    lw      $zero,16($s0)
    lw      $zero,32($s0)
    lw      $zero,48($s0)
    lw      $zero,64($s0)
    lw      $zero,80($s0)
    lw      $zero,96($s0)
    lw      $zero,112($s0)
    lw      $zero,128($s0)
    beam_edge H_EDGE_LAUNCH
    addu    $t8,$s7,$s4
    addiu   $t4,$t8,-H_EDGE_WRITE_LEAD
    wait_clock $t4
    mfc0    $fp,$9
    lw      $gp,16($s1)
    mfc0    $a3,$9
    wait_clock $t8
    mfc0    $a1,$9
accu_h_start_edge_write:
    sw      $s3,36($s1)
    mfc0    $a2,$9
    sync
    mfc0    $v0,$9

accu_h_start_edge_dispatch:
    andi    $t9,$s6,H_EDGE_FIELD
    beqz    $t9,.Ltap
     nop
    li      $t9,H_EDGE_FIELD_WAIT
    addu    $t9,$s7,$t9
    wait_clock $t9
    beam_edge H_EDGE_NEXT
.Ltap:
accu_h_start_edge_tap:
    addu    $t8,$s7,$s5
    wait_clock $t8

accu_h_start_edge_load:
    ring_prefix 0
    andi    $t9,$s6,H_EDGE_LONG
    beqz    $t9,.Lshort
     nop
    .rept WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    ring_step 0
    .endr
    mfc0    $t2,$9
    b       .Lsample
     nop
.Lshort:
    move    $t2,$t1
.Lsample:
accu_h_start_edge_sample:
    mfc0    $t3,$9
    lw      $t4,16($s1)
    mfc0    $t5,$9
    mfc0    $t8,$9
    lw      $t9,36($s1)
    mfc0    $s2,$9
    sw      $t8,H_EDGE_ECHO($s0)
    sw      $t9,H_EDGE_ECHO+4($s0)
    sw      $s2,H_EDGE_ECHO+8($s0)
    sw      $fp,H_EDGE_WRITE_BEAM($s0)
    sw      $gp,H_EDGE_WRITE_BEAM+4($s0)
    sw      $a3,H_EDGE_WRITE_BEAM+8($s0)
    sw      $a1,H_EDGE_WRITE($s0)
    sw      $a2,H_EDGE_WRITE+4($s0)
    sw      $v0,H_EDGE_WRITE+8($s0)
    sw      $t0,H_EDGE_START($s0)
    sw      $v1,H_EDGE_FIRST($s0)
    sw      $t1,H_EDGE_EIGHTH($s0)
    sw      $t2,H_EDGE_END($s0)
    sw      $t6,H_EDGE_POINTERS($s0)
    sw      $t7,H_EDGE_POINTERS+4($s0)
    sw      $a0,H_EDGE_POINTERS+8($s0)
    sw      $t3,H_EDGE_AFTER_BEAM($s0)
    sw      $t4,H_EDGE_AFTER_BEAM+4($s0)
    sw      $t5,H_EDGE_AFTER_BEAM+8($s0)
    move    $v0,$zero
.Lreturn:
accu_h_start_edge_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88
    .balign 32
accu_h_start_edge_code_end:

    .globl accu_h_start_fields_code, accu_h_start_fields_code_end
    .globl accu_h_start_fields_resume, accu_h_start_fields_abort
    .globl accu_h_start_fields_hook, accu_h_start_fields_recorded, accu_h_start_fields_poll
    .globl accu_h_start_fields_prepare, accu_h_start_fields_prepared
/* Installed only for the companion. The original write brackets stay
   in registers through this extension, and s7 returns the final field edge. */
accu_h_start_fields_code:
    beqz    $t9, .Lfields_done
     nop
accu_h_start_fields_prepare:
    lw      $t6,H_EDGE_HISTORY_FIELDS($s0)
    addiu   $t7,$s0,H_EDGE_HISTORY_FIRST
accu_h_start_fields_prepared:
    move    $s4,$zero
.Lnext_field:
    li      $t9,H_EDGE_FIELD_WAIT
    addu    $t9,$s7,$t9
    wait_clock $t9
accu_h_start_fields_poll:
    beam_edge 0,$t7,.Lfields_failed

    bnez    $s4,.Lfield_recorded
     addiu  $s4,$s4,1
    lw      $t5,H_EDGE_HISTORY_REWRITE($s0)
    addiu   $t8,$s7,H_EDGE_EARLY
    wait_clock $t8
    beqz    $t5,.Lrewrite_sham
     mfc0   $t0,$9
    sw      $s3,36($s1)
    b       .Lrewrite_sample
     nop
.Lrewrite_sham:
    nop
    nop
    nop
.Lrewrite_sample:
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    lw      $t3,16($s1)
    mfc0    $t4,$9
    sw      $t0,H_EDGE_HISTORY_WRITE($s0)
    sw      $t1,H_EDGE_HISTORY_WRITE+4($s0)
    sw      $t2,H_EDGE_HISTORY_WRITE+8($s0)
accu_h_start_fields_hook:
    sw      $t3,H_EDGE_HISTORY_WRITE+12($s0)
    sw      $t4,H_EDGE_HISTORY_WRITE+16($s0)
.Lfield_recorded:
accu_h_start_fields_recorded:
    addiu   $t6,$t6,-1
    bnez    $t6,.Lnext_field
     addiu  $t7,$t7,16
    lw      $t0,-16($t7)
    lw      $t1,-8($t7)
    lw      $t2,-4($t7)
    sw      $t0,H_EDGE_NEXT($s0)
    sw      $s7,H_EDGE_NEXT+4($s0)
    sw      $t1,H_EDGE_NEXT+8($s0)
    sw      $t2,H_EDGE_NEXT+12($s0)
.Lfields_done:
accu_h_start_fields_resume:
    nop                            /* Patched to jump to the original probe wait. */
    nop
.Lfields_failed:
accu_h_start_fields_abort:
    nop                            /* Patched to jump to the original epilogue. */
    addiu   $v0,$zero,1
    .balign 32
accu_h_start_fields_code_end:

/* The two conditional stores use identical instruction slots on each visit.
   All device reads and ordered Count stamps are shared with the sham. */
    .globl accu_h_start_clear_code, accu_h_start_clear_code_end
    .globl accu_h_start_clear_resume, accu_h_start_clear_resync
    .globl accu_h_start_clear_warm, accu_h_start_clear_warmed

    .macro control_event offset, value
    addiu   $t8,$s7,\offset
    wait_clock $t8
    beqz    $t5,1f
     mfc0   $t0,$9
    sw      \value,0($s1)
    b       2f
     nop
1:  nop
    nop
    nop
2:  mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    lw      $t8,0($s1)
    lw      $t9,16($s1)
    sw      $t0,0($t3)
    sw      $t1,4($t3)
    lw      $t0,36($s1)
    mfc0    $t1,$9
    sw      $t2,8($t3)
    sw      $t8,12($t3)
    sw      $t9,16($t3)
    sw      $t0,20($t3)
    sw      $t1,24($t3)
    .endm

accu_h_start_clear_code:
    sw      $t4,H_EDGE_HISTORY_WRITE+16($s0)
    lw      $t5,H_CLEAR_PLAN+H_CLEAR_INPUT($s0)
    lw      $t4,0($s1)
    lw      $t0,16($s1)
    sw      $t4,H_CLEAR_PLAN+H_CLEAR_ORIGINAL($s0)
    sw      $t0,H_CLEAR_PLAN+H_CLEAR_ORIGINAL_BEAM($s0)
    addiu   $t3,$s0,H_CLEAR_PLAN+H_CLEAR_DISABLE
    addiu   $t9,$zero,-4
    and     $t4,$t4,$t9
    control_event H_CLEAR_AGE,$t4
    lw      $t0,0($s1)
    sw      $t0,28($t3)
    addiu   $t8,$s7,H_CLEAR_AGE+H_CLEAR_HOLD-64
    wait_clock $t8
    lw      $t0,0($s1)
    lw      $t1,16($s1)
    addiu   $t3,$s0,H_CLEAR_PLAN+H_CLEAR_RESTORE
    sw      $t0,28($t3)
    sw      $t1,H_CLEAR_PLAN+H_CLEAR_ORIGINAL_BEAM+4($s0)
    lw      $t4,H_CLEAR_PLAN+H_CLEAR_ORIGINAL($s0)
    control_event H_CLEAR_AGE+H_CLEAR_HOLD,$t4
    andi    $t9,$t9,0x3fe
    sltu    $t9,$t9,$s2
    bnez    $t9,.Lclear_restart
     nop
accu_h_start_clear_resume:
    nop                            /* Patched to return to the field loop. */
    nop
.Lclear_restart:
    /* A restarted beam may reach the target before the normal field wait. */
    addiu   $t6,$t6,-1
    addiu   $t7,$t7,16
    li      $t9,H_CLEAR_RESTART_WAIT
    addu    $t9,$s7,$t9
    wait_clock $t9
accu_h_start_clear_resync:
    nop                            /* Patched to enter the next beam poll. */
    nop
    .macro warm_history
    /* The caller's packet source can evict already copied lines. Fill the
       whole fixed record after the final caller access and before the edge. */
    addiu   $t7,$s0,H_EDGE_HISTORY_FIRST
    .set offset,(H_EDGE_HISTORY_FIELDS & -16)
    .rept (H_EDGE_BYTES + H_EDGE_HISTORY_BYTES - offset) / 16
    lw      $zero,offset($s0)
    .set offset,offset+16
    .endr
    sync
    .endm
accu_h_start_clear_warm:
    warm_history
accu_h_start_clear_warmed:
    nop                            /* Patched to resume the existing field wait. */
    nop
    .balign 32
accu_h_start_clear_code_end:

    .section .rodata.accu64.after_scopes.final.5.vi_h_start_cadence,"a",@progbits
    .balign 32
    .globl accu_h_cadence_code, accu_h_cadence_code_end
    .globl accu_h_cadence_legacy, accu_h_cadence_return
    .globl accu_h_cadence_plan_warm, accu_h_cadence_plan_warmed
    .globl accu_h_cadence_insert, accu_h_cadence_second_lw
    .globl accu_h_cadence_dependent_lw, accu_h_cadence_paced_first

    /* The VHS2 field observer supplies the same edge and register state.
       Prepare the fixed output lines and prefetch this whole continuation
       before waiting for the opening. */
accu_h_cadence_code:
    andi    $t9,$s6,H_EDGE_FIELD
    beqz    $t9,accu_h_cadence_legacy
     nop
    lw      $t9,H_CADENCE_PLAN+H_CADENCE_BODY($s0)
    beqz    $t9,accu_h_cadence_legacy
     nop
    move    $t2,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lcadence_warm-1b
    addiu   $t1,$ra,accu_h_cadence_code_end-1b
    move    $ra,$t2
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Lcadence_warm
     nop
accu_h_cadence_legacy:
    nop                            /* Patched to the original VHS2 tap. */
    nop
    .balign 32
.Lcadence_warm:
    .set offset,H_CADENCE_PLAN
    .rept (H_CADENCE_BYTES + 15) / 16
    lw      $zero,offset($s0)
    .set offset,offset+16
    .endr
    addu    $t8,$s7,$s5
    addiu   $t9,$t9,-H_CADENCE_PACED
    beqz    $t9,.Lpaced
     move   $t3,$zero

    wait_clock $t8
    b       .Ldependent
     nop
    .balign 32
    .space 12
.Ldependent:
    mfc0    $t0,$9
accu_h_cadence_dependent_lw:
    ring_step 0
    move    $t6,$a0
    mfc0    $v1,$9
accu_h_cadence_second_lw:
    .rept PREFIX_LINES-1
    ring_step 0
    .endr
accu_h_cadence_insert:
    nop                            /* Move this slot to the chosen prefix. */
    move    $t7,$a0
    mfc0    $t1,$9
    sw      $t3,H_CADENCE_PLAN+H_CADENCE_MARK($s0)
    b       accu_h_cadence_return
     move   $t2,$t1

    /* Like ZVB1, each slot waits for a deadline on the original edge's
       Count clock and keeps both endpoints in registers. */
    .macro paced_step opening, closing, first=0
1:  mfc0    $v1,$9
    subu    $t9,$v1,$t8
    bltz    $t9,1b
     nop
    mfc0    \opening,$9
    .if \first
accu_h_cadence_paced_first:
    .endif
    ring_step 0
    addu    $a0,$a0,$zero
    mfc0    \closing,$9
    addiu   $t8,$t8,H_CADENCE_PERIOD
    .endm

    .balign 32
.Lpaced:
    sw      $a1,H_CADENCE_PLAN+H_CADENCE_SAVED($s0)
    sw      $a2,H_CADENCE_PLAN+H_CADENCE_SAVED+4($s0)
    sw      $a3,H_CADENCE_PLAN+H_CADENCE_SAVED+8($s0)
    sw      $v0,H_CADENCE_PLAN+H_CADENCE_SAVED+12($s0)
    paced_step $t0,$a1,1
    move    $s7,$a0
    paced_step $t1,$a2
    paced_step $t2,$a3
    paced_step $t3,$v0
    paced_step $t4,$s3
    paced_step $t5,$s4
    paced_step $t6,$s5
    paced_step $t7,$s6

    .macro store_pair opening, closing
    sw      \opening,cut($s0)
    sw      \closing,cut+4($s0)
    .set cut,cut+8
    .endm
    .set cut,H_CADENCE_PLAN+H_CADENCE_CUTS
    store_pair $t0,$a1
    store_pair $t1,$a2
    store_pair $t2,$a3
    store_pair $t3,$v0
    store_pair $t4,$s3
    store_pair $t5,$s4
    store_pair $t6,$s5
    store_pair $t7,$s6
    move    $v1,$a1
    move    $t1,$s6
    move    $t2,$s6
    move    $t6,$s7
    move    $t7,$a0
    lw      $a1,H_CADENCE_PLAN+H_CADENCE_SAVED($s0)
    lw      $a2,H_CADENCE_PLAN+H_CADENCE_SAVED+4($s0)
    lw      $a3,H_CADENCE_PLAN+H_CADENCE_SAVED+8($s0)
    lw      $v0,H_CADENCE_PLAN+H_CADENCE_SAVED+12($s0)
accu_h_cadence_return:
    nop                            /* Patched to the original post-probe sampling. */
    nop
accu_h_cadence_plan_warm:
    /* This image is installed before the visit. Warm the tail containing
       the plan trampoline before the field observer can jump to it. */
    warm_history
accu_h_cadence_plan_warmed:
    nop                            /* Patched to the original field wait. */
    nop
    .balign 32
accu_h_cadence_code_end:

    .section .rodata.accu64.after_scopes.final.9.vi_h_start_dpc,"a",@progbits
    .balign 32
    .globl accu_h_dpc_code, accu_h_dpc_code_end, accu_h_dpc_reads, accu_h_dpc_resume
accu_h_dpc_code:
    andi    $t9,$s6,H_EDGE_FIELD
    beqz    $t9,accu_h_dpc_resume
     nop
    addu    $t8,$s7,$s5
    addiu   $t8,$t8,-H_DPC_LEAD
    wait_clock $t8
    lui     $t8,0xa410
    lui     $t9,0xa430
    mfc0    $t0,$9
accu_h_dpc_reads:
    lw      $t1,12($t8)            /* DPC_STATUS */
    lw      $t2,0($t8)             /* DPC_START */
    lw      $t3,8($t8)             /* DPC_CURRENT */
    lw      $t4,4($t8)             /* DPC_END */
    lw      $t5,20($t8)            /* DPC_BUFBUSY */
    lw      $t6,8($t9)             /* MI_INTR */
    mfc0    $t7,$9
    sw      $t0,H_DPC_PLAN($s0)
    sw      $t1,H_DPC_PLAN+4($s0)
    sw      $t2,H_DPC_PLAN+8($s0)
    sw      $t3,H_DPC_PLAN+12($s0)
    sw      $t4,H_DPC_PLAN+16($s0)
    sw      $t5,H_DPC_PLAN+20($s0)
    sw      $t6,H_DPC_PLAN+24($s0)
    sw      $t7,H_DPC_PLAN+28($s0)
accu_h_dpc_resume:
    nop                            /* Patched to the original VHS2 tap. */
    nop
    .balign 32
accu_h_dpc_code_end:
