#include "rdp_sustained_rsp_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.95.sustained_rsp,"a",@progbits
    .balign 32
    .globl accu_sustained_cpu, accu_sustained_end_age, accu_sustained_pre_age, accu_sustained_sp_age
accu_sustained_cpu:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    bgezal  $zero,1f
     move   $s0,$a0
1:  addiu   $t0,$ra,.Lhot-1b
    .globl accu_sca_warm_limit
accu_sca_warm_limit:
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    .macro gate deadline, patch
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
    .ifnb \patch
    .globl \patch
\patch:
    .endif
     nop
    .endm

    .macro stamp offset
    sw      $t0,\offset($s0)
    sw      $t1,\offset+4($s0)
    .endm

    .macro read_reg base, slot, offset
    mfc0    $t0,$9
    lw      $t1,\slot(\base)
    mfc0    $t2,$9
    sw      $t0,\offset($s0)
    sw      $t1,\offset+4($s0)
    sw      $t2,\offset+8($s0)
    .endm

    .macro tag addr, offset
    cache   0x05,0(\addr)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .balign 32
.Lhot:
    move    $t0,$s0
    addiu   $t1,$s0,SCA_SAMPLE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    lw      $s1,SCA_PLAN_FIRST($s0)
    lw      $s2,SCA_PLAN_SECOND($s0)
    lw      $s3,SCA_PLAN_END($s0)
    lw      $s7,SCA_PLAN_OBSERVER($s0)
    lw      $a0,SCA_PLAN_STORE($s0)
    lw      $t0,4($a0)
    .globl accu_sca_warm_first
accu_sca_warm_first:
    lw      $t0,0($s1)
    lw      $t0,0($s2)
    mfc0    $fp,$28
    mfc0    $gp,$29
    tag     $s1,SCA_PRE_TAGS
    tag     $s2,SCA_PRE_TAGS+4
    lui     $s4,0xa410
    lui     $s5,0xa404
    lui     $s6,0xa430
    lui     $t7,0xa440

    lui     $t8,%hi(SCA_EDGE_LIMIT)
    addiu   $t8,$t8,%lo(SCA_EDGE_LIMIT)
    mfc0    $t9,$9
#ifdef SCA_CPU_IMAGE_ONLY
    b       .Lpressure_phase
     addu   $t8,$t8,$t9
#else
    addu    $t8,$t8,$t9
    lw      $t6,16($t7)
#endif
.Lline:
    mfc0    $t0,$9
    lw      $t1,16($t7)
    mfc0    $t2,$9
    andi    $t3,$t6,0x3ff
    xori    $t3,$t3,SCA_LINE-2
    andi    $t4,$t1,0x3ff
    xori    $t4,$t4,SCA_LINE
    or      $t3,$t3,$t4
    beqz    $t3,.Lbeam
     subu   $t3,$t2,$t8
    bgez    $t3,.Lreturn
     move   $t9,$t0
    b       .Lline
     move   $t6,$t1
.Lbeam:
    sw      $t6,SCA_EDGE+0($s0)
    sw      $t1,SCA_EDGE+4($s0)
    sw      $t9,SCA_EDGE+8($s0)
    sw      $t2,SCA_EDGE+12($s0)
    ori     $t0,$zero,1
    sw      $t0,SCA_PROGRESS($s0)

accu_sustained_end_age:
    addiu   $a1,$t2,SCA_END_AGE
accu_sustained_pre_age:
    addiu   $a2,$t2,SCA_PRE_AGE
accu_sustained_sp_age:
    addiu   $a3,$t2,SCA_SP_AGE
    gate    $a1
    mfc0    $t0,$9
    sw      $s3,4($s4)
    sync
    mfc0    $t1,$9
    stamp   SCA_OFFER
    gate    $a2,accu_sca_pre_gate_slot
    read_reg $s4,8,SCA_BEFORE_SP

    gate    $a3,accu_sca_release_gate_slot
    ori     $t2,$zero,1
    mfc0    $t0,$9
    sw      $t2,16($s5)           /* Clear HALT; interrupt-on-BREAK is armed. */
    sync
    mfc0    $t1,$9
    stamp   SCA_RELEASE
    ori     $t2,$zero,2
    sw      $t2,SCA_PROGRESS($s0)
    move    $a2,$t0               /* Last negative Cause aperture. */
    move    $a3,$t1
    .globl accu_sca_prepare_loop
accu_sca_prepare_loop:
    move    $t7,$zero
    lui     $t8,%hi(SCA_LIMIT)
    addiu   $t8,$t8,%lo(SCA_LIMIT)
    addu    $t8,$t8,$t1
    .globl accu_sca_load_group
accu_sca_load_group:
.Lcpu:
    .rept SCA_LOADS
    lw      $s1,0($s1)
    .endr
    addiu   $t7,$t7,1
    sw      $t7,4($a0)           /* Resident sink or the next dirty victim. */
    mfc0    $t0,$9
    mfc0    $t4,$13
    andi    $t3,$t4,0x400
    mfc0    $t1,$9
    bnez    $t3,.Lsp_done
     subu   $t3,$t1,$t8
    move    $a2,$t0
    bgez    $t3,.Lcpu_saved
     move   $a3,$t1
    .globl accu_sca_repeat_loop
accu_sca_repeat_loop:
    b       .Lcpu
     nop
.Lsp_done:
    sw      $t0,SCA_SP+8($s0)
    sw      $t1,SCA_SP+12($s0)
    ori     $t0,$zero,3
    sw      $t0,SCA_PROGRESS($s0)
    .globl accu_sca_save_cpu
accu_sca_save_cpu:
.Lcpu_saved:
    sw      $a2,SCA_SP+0($s0)
    sw      $a3,SCA_SP+4($s0)
    sw      $t4,SCA_SP+16($s0)
    sw      $t7,SCA_CPU+0($s0)
    sw      $s1,SCA_CPU+4($s0)
    read_reg $s4,8,SCA_CURRENT
    lw      $t0,12($s4)
    sw      $t0,SCA_CURRENT+12($s0)
    tag     $s1,SCA_POST_TAGS
    tag     $s2,SCA_POST_TAGS+4

    lui     $t0,(SCA_COMMAND >> 16)
    beq     $s3,$t0,.Lreturn
     addiu  $v0,$s4,8
    bnez    $s7,1f
     addiu  $v1,$zero,-1
    b       2f
     nop
1:  addiu   $v0,$s6,8
    ori     $v1,$zero,0x20
    move    $s3,$v1
2:  lw      $t8,SCA_RELEASE+4($s0)
    lui     $t0,%hi(SCA_LIMIT)
    addiu   $t0,$t0,%lo(SCA_LIMIT)
    addu    $t8,$t8,$t0
    mfc0    $t0,$9
    addiu   $a1,$t0,SCA_DP_STEP
    move    $t5,$zero
    move    $t6,$zero
    move    $t9,$zero
.Lendpoint:
    gate    $a1
    addiu   $a1,$a1,SCA_DP_STEP
    mfc0    $t0,$9
    lw      $t1,0($v0)
    mfc0    $t2,$9
    and     $t3,$t1,$v1
    beq     $t3,$s3,.Ldp_done
     subu   $t3,$t2,$t8
    move    $t5,$t0
    move    $t6,$t1
    bltz    $t3,.Lendpoint
     move   $t9,$t2
    b       .Ldp_save
     nop
.Ldp_done:
    sw      $t0,SCA_DP_FIRST($s0)
    sw      $t1,SCA_DP_FIRST+4($s0)
    sw      $t2,SCA_DP_FIRST+8($s0)
    lw      $t0,SCA_PROGRESS($s0)
    ori     $t0,$t0,4
    sw      $t0,SCA_PROGRESS($s0)
.Ldp_save:
    sw      $t5,SCA_DP_LAST($s0)
    sw      $t6,SCA_DP_LAST+4($s0)
    sw      $t9,SCA_DP_LAST+8($s0)
.Lreturn:
    mtc0    $fp,$28
    mtc0    $gp,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
#ifdef SCA_CPU_IMAGE_ONLY
    /* STR1/SMP1. Bracket the first BANK change after the middle
       of halfline 184, before END or release. One VI line lasts
       about 2986 Count. Both transition directions are measured. */
.Lpressure_phase:
    lw      $t6,16($t7)
    lw      $v0,CRF_OPEN($s0)
    beqz    $v0,.Lline
     lui    $v1,0xa470
    /* Enter 184 from 182 even if the call landed partway into 184. */
    ori     $v0,$zero,SCA_LINE-10
.Lapproach:
    mfc0    $t9,$9
    lw      $t6,16($t7)
    subu    $t3,$t9,$t8
    bgez    $t3,.Lreturn
     andi   $t3,$t6,0x3ff
    bne     $t3,$v0,.Lapproach
     nop
    xori    $t3,$v0,SCA_LINE-8
    bnez    $t3,.Lapproach
     ori    $v0,$zero,SCA_LINE-8
    addiu   $t9,$t9,1493
.Lmidline:
    mfc0    $t4,$9
    subu    $t3,$t4,$t9
    bltz    $t3,.Lmidline
     nop
    lw      $t5,16($v1)
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($v1)
    mfc0    $t2,$9
    subu    $t3,$t2,$t8
    bgez    $t3,.Lreturn
     xor    $t3,$t1,$t5
    sll     $t3,$t3,15
    bltz    $t3,.Lchanged
     nop
    b       .Lbank
     move   $t4,$t0
.Lchanged:
    /* Observer is already in s7. Return the sampled RI word there
       without touching any additional data-cache indices. */
    sw      $t1,SCA_PLAN_OBSERVER($s0)
    sw      $t4,CRF_OPEN($s0)
    sw      $t2,CRF_CLOSE($s0)
    mfc0    $t9,$9
    b       .Lline
     lw     $t6,16($t7)
#endif
    .balign 32
.Lhot_end:
    .globl accu_sca_cpu_padding
accu_sca_cpu_padding:
    .org accu_sustained_cpu+SCA_CODE_BYTES

#ifndef SCA_CPU_IMAGE_ONLY
#define SCA_WORKER_ENTRY accu_sustained_rsp
#define SCA_WORKER_BREAK accu_sustained_rsp_break
#define SCA_WORKER_END accu_sustained_rsp_end
#define SCA_WORKER_GROUPS SCA_GROUPS
#include "rdp_sustained_rsp_worker.inc"

    .section .rodata.accu64.after_scopes.final.138.sp_clean_refill_prefix,"a",@progbits
    .balign 16
    .globl accu_crf_prepare, accu_crf_repeat, accu_crf_repeat_end, accu_crf_hook, accu_crf_hook_end
    .globl accu_crf_latch_close, accu_crf_publish, accu_crf_publish_return, accu_crf_clear_counter
accu_crf_prepare:
    lui     $t8,%hi(SCA_LIMIT)
    addiu   $t8,$t8,%lo(SCA_LIMIT)
    addu    $t8,$t8,$t1
    mfc0    $t5,$9
accu_crf_repeat:
    jr      $s7
     move   $s7,$t6
accu_crf_repeat_end:
accu_crf_clear_counter:
    move    $t7,$zero
accu_crf_hook:
    nop                         /* Branch to the original load group. */
accu_crf_latch_close:
     move   $t9,$t0
accu_crf_publish:
    sw      $a2,SCA_SP($s0)
    sw      $t5,CRF_OPEN($s0)
    sw      $t9,CRF_CLOSE($s0)
accu_crf_publish_return:
    nop                         /* Branch past the original two stores. */
     nop
accu_crf_hook_end:
    .if accu_crf_hook_end - accu_crf_hook > 32
    .error "Refill prefix hooks must fit one warmed instruction line"
    .endif
#endif
    .set pop
