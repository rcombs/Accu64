#include "rdp_wrap_program.h"

    .set noreorder
    .set noat
    .set nomacro
    .section .rodata.accu64.after_timing.rdp_wrap_program,"a",@progbits
    .balign 32
    .globl accu_rdp_wrap_program
    .type accu_rdp_wrap_program,@object
accu_rdp_wrap_program:
    /* a0: fixed result, a1: fixed plan and ABI saves. No caller stack,
     * external calls or absolute code addresses after entry. */
    sd      $s0,WRAP_PLAN_SAVE+0($a1)
    sd      $s1,WRAP_PLAN_SAVE+8($a1)
    sd      $s2,WRAP_PLAN_SAVE+16($a1)
    sd      $s3,WRAP_PLAN_SAVE+24($a1)
    sd      $s4,WRAP_PLAN_SAVE+32($a1)
    sd      $s5,WRAP_PLAN_SAVE+40($a1)
    sd      $s6,WRAP_PLAN_SAVE+48($a1)
    sd      $s7,WRAP_PLAN_SAVE+56($a1)
    sd      $s8,WRAP_PLAN_SAVE+64($a1)
    sd      $ra,WRAP_PLAN_SAVE+72($a1)
    move    $s0,$a0
    move    $s1,$a1
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_rdp_wrap_program-1b
    addiu   $t1,$t0,WRAP_IMAGE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    /* Prewarm every live result/plan line after entering the image. */
    lw      $zero,-32($s0)
    lw      $zero,-16($s0)
    move    $t0,$s0
    addiu   $t1,$s0,WRAP_RUN_BYTES
3:  lw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    move    $t0,$s1
    addiu   $t1,$s1,WRAP_PLAN_BYTES
4:  lw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,4b
     nop
    lui     $s4,0xa430
    lui     $s5,0xa410
    lui     $s6,0xa404
    lui     $s7,0xa440

    .macro stamp reg
    mfc0    \reg,$9
    subu    \reg,\reg,$s3
    .endm
    .macro wait_line line
    mfc0    $t2,$9
    lw      $t3,WRAP_PLAN_ALIGN_LIMIT($s1)
.Lline\@:
    lw      $t0,16($s7)
    andi    $t0,$t0,0x3fe
    addiu   $t1,$zero,\line
    beq     $t0,$t1,.Lline_done\@
     nop
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    sltu    $t0,$t0,$t3
    bnez    $t0,.Lline\@
     nop
    b       .Lsetup_failed
     nop
.Lline_done\@:
    .endm
    /* a3 points to a private snapshot. Only t0 is clobbered. */
    .macro snapshot
    stamp   $t0
    sw      $t0,0($a3)
    lw      $t0,0($s5)
    sw      $t0,8($a3)
    lw      $t0,4($s5)
    sw      $t0,12($a3)
    lw      $t0,8($s5)
    sw      $t0,16($a3)
    lw      $t0,12($s5)
    sw      $t0,20($a3)
    lw      $t0,8($s4)
    sw      $t0,24($a3)
    stamp   $t0
    sw      $t0,4($a3)
    .endm
    .macro copy_snapshot offset
    .irp word,0,4,8,12,16,20,24
    lw      $t0,\word($a3)
    sw      $t0,\offset+\word($s0)
    .endr
    .endm
    .macro acknowledge_dp
    stamp   $t0
    sw      $t0,WRO_ACK($s0)
    addiu   $t0,$zero,0x800
    sw      $t0,0($s4)
    sync
    stamp   $t0
    sw      $t0,WRO_ACK+4($s0)
    lw      $t0,8($s4)
    sw      $t0,WRO_AFTER_ACK($s0)
    addiu   $t0,$zero,1
    sw      $t0,WRAP_PLAN_FINISHED($s1)
    .endm

    /* Reset endpoints and the idle cursor before field alignment. */
    lw      $t0,WRAP_PLAN_PIXELS($s1)
    sw      $zero,0($t0)
    lui     $t1,0x2
    ori     $t1,$t1,0x57fc
    addu    $t0,$t0,$t1
    sw      $zero,0($t0)
    lw      $t0,WRAP_PLAN_START($s1)
    sw      $t0,0($s5)
    sync
    sw      $t0,4($s5)
    sync
    wait_line 190
    wait_line 192
    lw      $t0,4($s5)
    lw      $t1,WRAP_PLAN_START($s1)
    bne     $t0,$t1,.Lsetup_failed
     nop
    lw      $t0,12($s5)
    andi    $t0,$t0,0x740
    bnez    $t0,.Lsetup_failed
     nop
    /* Inline the fixture's two silent AI descriptors before the epoch. */
    lui     $t0,0xa450
    addiu   $t1,$zero,1
    sw      $t1,8($t0)
    addiu   $t1,$zero,1520
    sw      $t1,16($t0)
    addiu   $t1,$zero,15
    sw      $t1,20($t0)
    lw      $t1,WRAP_PLAN_PCM($s1)
    sw      $t1,0($t0)
    addiu   $t2,$zero,WRAP_AI_BYTES
    sw      $t2,4($t0)
    addiu   $t1,$t1,WRAP_AI_NEXT
    sw      $t1,0($t0)
    sw      $t2,4($t0)
    sync
    mfc0    $s3,$9
    sw      $s3,WRAP_PLAN_EPOCH($s1)
    lw      $t1,16($s7)
    sw      $t1,WRO_BEAM($s0)
    lw      $t1,8($t0)
    sw      $t1,WRO_AI($s0)

    .macro yield_event index, deadline, limit, pc, request
    addiu   $s8,$s0,WRO_SP+WRAP_SP_BYTES*\index
    addiu   $t1,$zero,\deadline
.Ldeadline\@:
    stamp   $t0
    sltu    $t0,$t0,$t1
    bnez    $t0,.Ldeadline\@
     nop
    stamp   $t0
    sw      $t0,0($s8)
    .if \index == 0
    lui     $t0,0xa400
    sw      $zero,WRAP_OBSERVATION($t0)
    .endif
    lui     $t0,0xa408
    addiu   $t1,$zero,\pc
    sw      $t1,0($t0)
    sync
    .if \request
    addiu   $t1,$zero,0x2d2d
    .else
    addiu   $t1,$zero,0x2b2d
    .endif
    sw      $t1,16($s6)
    sync
    stamp   $t0
    sw      $t0,4($s8)
    .if \limit
    addiu   $a0,$zero,\limit
    .else
    lw      $a0,WRAP_PLAN_LIMIT($s1)
    .endif
    bal     .Lwait_sp
     nop
    beqz    $v0,.Lsp_failed
     nop
    addiu   $a3,$s0,WRAP_SNAPSHOT_BYTES*\index
    snapshot
    .endm

    yield_event 0,0,WRAP_AUDIO_FIRST-400,WRAP_GFX_ENTRY,1
    yield_event 1,WRAP_AUDIO_FIRST,WRAP_GFX_SECOND-400,WRAP_AUDIO_ENTRY,0
    yield_event 2,WRAP_GFX_SECOND,WRAP_AUDIO_SECOND-400,WRAP_GFX_RESUME,1
    yield_event 3,WRAP_AUDIO_SECOND,WRAP_GFX_FINAL-400,WRAP_AUDIO_ENTRY,0
    yield_event 4,WRAP_GFX_FINAL,0,WRAP_GFX_RESUME,0
    lui     $t0,0xa400
    lw      $t1,WRAP_OBSERVATION($t0)
    sw      $t1,WRAP_PLAN_SEGMENTS($s1)
    lui     $t0,0xa450
    lw      $t1,8($t0)
    sw      $t1,WRO_AI+4($s0)
    lw      $t0,WRAP_PLAN_FINISHED($s1)
    bnez    $t0,.Lreturn
     nop

    /* Preserve the original two-stage observer: joint DPC samples until
     * both cursor edges, then only MI.DP reads during the renderer tail. */
.Ldrain:
    stamp   $t0
    lw      $t1,WRAP_PLAN_LIMIT($s1)
    sltu    $t0,$t0,$t1
    beqz    $t0,.Lreturn
     nop
    lw      $t0,WRO_HANDOFF+4($s0)
    beqz    $t0,.Ljoint
     nop
    lw      $t0,WRO_CURRENT+4($s0)
    beqz    $t0,.Ljoint
     nop
    stamp   $t2
    lw      $t0,8($s4)
    andi    $t0,$t0,0x20
    beqz    $t0,.Ldp_clear
     nop
    lw      $t0,WRAP_PLAN_LAST_DP($s1)
    sw      $t0,WRO_DP($s0)
    stamp   $t0
    sw      $t0,WRO_DP+4($s0)
    addiu   $a3,$s0,-32
    snapshot
    b       .Ldp_complete
     nop
.Ldp_clear:
    sw      $t2,WRAP_PLAN_LAST_DP($s1)
    b       .Ldrain
     nop
.Ljoint:
    addiu   $a3,$s0,-32
    snapshot
    lw      $t0,WRO_HANDOFF+4($s0)
    bnez    $t0,.Lcheck_current
     nop
    lw      $t0,12($a3)
    lw      $t1,WRAP_PLAN_END($s1)
    bne     $t0,$t1,.Lcheck_current
     nop
    lw      $t0,16($a3)
    lw      $t1,WRAP_PLAN_NEXT($s1)
    sltu    $t1,$t0,$t1
    bnez    $t1,.Lcheck_current
     nop
    lw      $t1,WRAP_PLAN_END($s1)
    sltu    $t1,$t1,$t0
    bnez    $t1,.Lcheck_current
     nop
    lw      $t0,20($a3)
    andi    $t0,$t0,0x600
    bnez    $t0,.Lcheck_current
     nop
    copy_snapshot WRO_HANDOFF
.Lcheck_current:
    lw      $t0,WRO_CURRENT+4($s0)
    bnez    $t0,.Lcheck_joint_dp
     nop
    lw      $t0,16($a3)
    lw      $t1,WRAP_PLAN_END($s1)
    bne     $t0,$t1,.Lcurrent_short
     nop
    lw      $t0,WRAP_PLAN_LAST_SHORT($s1)
    sw      $t0,WRO_CURRENT($s0)
    lw      $t0,4($a3)
    sw      $t0,WRO_CURRENT+4($s0)
    b       .Lcheck_joint_dp
     nop
.Lcurrent_short:
    lw      $t0,0($a3)
    sw      $t0,WRAP_PLAN_LAST_SHORT($s1)
.Lcheck_joint_dp:
    lw      $t0,24($a3)
    andi    $t0,$t0,0x20
    beqz    $t0,.Ljoint_clear
     nop
    lw      $t0,WRAP_PLAN_LAST_DP($s1)
    sw      $t0,WRO_DP($s0)
    lw      $t0,4($a3)
    sw      $t0,WRO_DP+4($s0)
    b       .Ldp_complete
     nop
.Ljoint_clear:
    lw      $t0,0($a3)
    sw      $t0,WRAP_PLAN_LAST_DP($s1)
    b       .Ldrain
     nop
.Ldp_complete:
    copy_snapshot WRO_TERMINAL
    acknowledge_dp
    b       .Lreturn
     nop
.Lsetup_failed:
    addiu   $t0,$zero,1
    sw      $t0,WRO_FAILED($s0)
    b       .Lreturn
     nop
.Lsp_failed:
    lw      $t0,WRO_FAILED($s0)
    ori     $t0,$t0,2
    sw      $t0,WRO_FAILED($s0)
.Lreturn:
    move    $t9,$s1
    ld      $s0,WRAP_PLAN_SAVE+0($t9)
    ld      $s1,WRAP_PLAN_SAVE+8($t9)
    ld      $s2,WRAP_PLAN_SAVE+16($t9)
    ld      $s3,WRAP_PLAN_SAVE+24($t9)
    ld      $s4,WRAP_PLAN_SAVE+32($t9)
    ld      $s5,WRAP_PLAN_SAVE+40($t9)
    ld      $s6,WRAP_PLAN_SAVE+48($t9)
    ld      $s7,WRAP_PLAN_SAVE+56($t9)
    ld      $s8,WRAP_PLAN_SAVE+64($t9)
    ld      $ra,WRAP_PLAN_SAVE+72($t9)
    jr      $ra
     nop

    /* Larger local routine, entirely in the copied image. t8/t9 retain
     * the last clear SP bracket and this event's absolute deadline. */
.Lwait_sp:
    lw      $t8,0($s8)
    move    $t9,$a0
.Lsp_poll:
    stamp   $t0
    lw      $t1,8($s4)
    stamp   $t2
    lw      $t3,WRAP_PLAN_ACCEPTED($s1)
    bnez    $t3,.Lsp_current
     nop
    lw      $t3,4($s5)
    lw      $t4,WRAP_PLAN_END($s1)
    bne     $t3,$t4,.Lend_short
     nop
    lw      $t3,12($s5)
    andi    $t3,$t3,0x600
    bnez    $t3,.Lend_short
     nop
    addiu   $t3,$zero,1
    sw      $t3,WRAP_PLAN_ACCEPTED($s1)
    /* Retain the acceptance read traffic of the original fixture. */
    lw      $zero,4($s5)
    lw      $zero,8($s5)
    lw      $zero,12($s5)
    lw      $zero,8($s4)
    lw      $zero,16($s7)
    b       .Lsp_current
     nop
.Lend_short:
    sw      $t2,WRAP_PLAN_LAST_END($s1)
.Lsp_current:
    lw      $t3,WRO_CURRENT+4($s0)
    bnez    $t3,.Lsp_dp
     nop
    stamp   $t4
    lw      $t3,8($s5)
    lw      $t5,WRAP_PLAN_END($s1)
    bne     $t3,$t5,.Lsp_short
     nop
    lw      $t3,WRAP_PLAN_LAST_SHORT($s1)
    sw      $t3,WRO_CURRENT($s0)
    stamp   $t3
    sw      $t3,WRO_CURRENT+4($s0)
    b       .Lsp_dp
     nop
.Lsp_short:
    sw      $t4,WRAP_PLAN_LAST_SHORT($s1)
.Lsp_dp:
    andi    $t3,$t1,0x20
    bnez    $t3,.Learly_dp
     nop
    sw      $t0,WRAP_PLAN_LAST_DP($s1)
    b       .Lsp_ready
     nop
.Learly_dp:
    lw      $t3,WRO_DP+4($s0)
    bnez    $t3,.Lsp_ready
     nop
    lw      $t3,WRAP_PLAN_LAST_DP($s1)
    sw      $t3,WRO_DP($s0)
    sw      $t2,WRO_DP+4($s0)
    lw      $t3,WRO_FAILED($s0)
    ori     $t3,$t3,32
    sw      $t3,WRO_FAILED($s0)
    /* Fault recovery has priority over the measurement. */
    acknowledge_dp
.Lsp_ready:
    andi    $t3,$t1,1
    beqz    $t3,.Lsp_not_ready
     nop
    sw      $t8,8($s8)
    sw      $t2,12($s8)
    lw      $t3,16($s6)
    sw      $t3,20($s8)
    lui     $t4,0xa408
    lw      $t3,0($t4)
    sw      $t3,16($s8)
    sw      $t1,24($s8)
    lw      $zero,4($s5)
    lw      $zero,8($s5)
    lw      $zero,12($s5)
    addiu   $t3,$zero,8
    sw      $t3,16($s6)
    sync
    lw      $t3,8($s4)
    sw      $t3,28($s8)
    jr      $ra
     addiu  $v0,$zero,1
.Lsp_not_ready:
    move    $t8,$t0
    sltu    $t3,$t0,$t9
    bnez    $t3,.Lsp_poll
     nop
    jr      $ra
     move   $v0,$zero
    .balign 32
    .org accu_rdp_wrap_program+WRAP_IMAGE_BYTES
    .size accu_rdp_wrap_program,.-accu_rdp_wrap_program
