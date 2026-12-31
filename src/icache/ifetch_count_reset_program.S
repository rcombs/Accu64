#include "ifetch_count_reset_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.uncached_count_reset,"a",@progbits
    .balign 32
    .globl scr_runner, scr_phase_target, scr_strobe_gate, scr_bank_age, scr_ledger_capture
    .globl scr_bank_poll, scr_absolute_gate, scr_absolute_operand, scr_warm_limit
    .globl scr_edge_ri_capture, scr_absolute_ri, scr_absolute_prime
    .globl scr_done_store, scr_restore_regs, scr_page_prime
    .globl scr_after_close, scr_spill, scr_post_ri, scr_post_vi
    .globl scr_entry_pad, ccr_ops
    .globl scr_close_first, scr_close_first_spill, scr_marker_spill
scr_runner:
    /* a0 is the fixed live record, a1 the target, a2 the DPC origin,
       and a3 the requested phase. No caller stack is live in this image. */
    sd      $ra,SCR_SAVED($a0)
    sd      $s0,SCR_SAVED+8($a0)
    sd      $s1,SCR_SAVED+16($a0)
    sd      $s2,SCR_SAVED+24($a0)
    sd      $s3,SCR_SAVED+32($a0)
    sd      $s4,SCR_SAVED+40($a0)
    sd      $s5,SCR_SAVED+48($a0)
    sd      $s6,SCR_SAVED+56($a0)
    move    $s0,$a0
    li      $s1,SCR_LEDGER
    lw      $s3,SCR_SEED($s0)

    li      $t0,SCR_RUNNER
scr_warm_limit:
    addiu   $t1,$t0,SCR_RUN_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,SCR_BODY
    addiu   $t1,$t0,SCR_BODY_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

scr_bank_poll:
    sru_refresh_poll
    move    $s4,$v0
    move    $s5,$t7
    beqz    $v1,.Lrestore
     lw     $s2,16($t9)
    /* Fix the RAM body page even when the selected entry is SP memory.
       The uncached primer is the last data access before the launch. */
scr_page_prime:
    li      $t0,SCR_PRIME | 0x20000000
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
scr_bank_age:
    addiu   $t2,$s5,SCR_AGE
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,3b
     nop
    lui     $t9,SCR_RUNNER>>16
scr_phase_target:
    ori     $t9,$t9,(SCR_RUNNER & 0xffff)+(.Lgate-scr_runner)+20
    accu_count_phase_jump $a2

    .balign 32
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
scr_entry_pad:
    nop
    jalr    $a1
     nop
scr_close_first:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync

scr_after_close:
    sw      $t3,SCR_OPEN($s0)
    sw      $t4,SCR_OPEN+4($s0)
scr_spill:
    sw      $t5,SCR_OPEN+8($s0)
scr_close_first_spill:
    sw      $t6,SCR_CLOSE($s0)
    sw      $t7,SCR_CLOSE+4($s0)
    sw      $t8,SCR_CLOSE+8($s0)
    sw      $s4,SCR_EDGE($s0)
    sw      $s5,SCR_EDGE+4($s0)
scr_edge_ri_capture:
    sw      $s2,SCR_RI($s0)
    sw      $s6,SCR_PRIMED($s0)
    sw      $v0,SCR_GPR($s0)
    sw      $v1,SCR_LATE($s0)
scr_marker_spill:
    sw      $a1,SCR_MARKER($s0)
    lui     $t0,0xa470
scr_post_ri:
    lw      $t1,16($t0)
    sw      $t1,SCR_RI+4($s0)
    lui     $t0,0xa440
scr_post_vi:
    lw      $t1,0($t0)
    sw      $t1,SCR_VI($s0)
scr_ledger_capture:
    lw      $t1,0($s1)
    sw      $t1,SCR_EARLY($s0)
    /* The register-only consumer preserves its bypass value until
       after the fixed delayed copy and closing triplet. */
    sw      $a3,SCR_COPY($s0)
scr_done_store:
    ori     $t1,$zero,1
    sw      $t1,SCR_DONE($s0)
.Lrestore:
scr_restore_regs:
    move    $t0,$s0
    ld      $ra,SCR_SAVED($t0)
    ld      $s0,SCR_SAVED+8($t0)
    ld      $s1,SCR_SAVED+16($t0)
    ld      $s2,SCR_SAVED+24($t0)
    ld      $s3,SCR_SAVED+32($t0)
    ld      $s4,SCR_SAVED+40($t0)
    ld      $s5,SCR_SAVED+48($t0)
    ld      $s6,SCR_SAVED+56($t0)
    jr      $ra
     nop
    /* The strobe scope substitutes the phase target only. Additional
       NOPs sit in the existing warm image padding and enter .Lopen
       through the same branch and delay slot as the original runway. */
    .balign 32
    .rept 5 + (SCR_STROBE_STEPS - 1) * SCR_STROBE_STEP
    nop
    .endr
scr_strobe_gate:
    b       .Lopen
     nop

    /* Post-body and control BANK brackets. Warm the whole poll before
       sampling. Between samples only the RI load can touch the bus. */
    .balign 32
    .globl scr_strobe_poll
scr_strobe_poll:
    lui     $t0,SCR_RUNNER>>16
    ori     $t0,$t0,(SCR_RUNNER & 0xffff)+(scr_strobe_poll-scr_runner)
    addiu   $t1,$t0,.Lpoll_end-scr_strobe_poll
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa470
    lui     $t1,1
    mfc0    $t2,$9
    lw      $t4,16($t0)
    andi    $t5,$t4,1
    mfc0    $t5,$9
    move    $t3,$t2
2:  mfc0    $t6,$9
    lw      $t7,16($t0)
    andi    $t8,$t7,1
    mfc0    $t8,$9
    subu    $v1,$t8,$t2
    sltu    $v1,$v1,$a2
    beqz    $v1,5f
     xor    $v1,$t4,$t7
    and     $v1,$v1,$t1
    beqz    $v1,4f
     and    $v1,$t7,$t1
    beqz    $a1,3f
     nop
    bnez    $v1,4f
     nop
3:  sw      $t3,0($a0)
    sw      $t8,4($a0)
    sw      $t7,8($a0)
    jr      $ra
     ori    $v0,$zero,1
4:  move    $t3,$t6
    b       2b
     move   $t4,$t7
5:  jr      $ra
     move   $v0,$zero
    .balign 32
.Lpoll_end:
    .org scr_runner+SCR_RUN_BYTES

    /* SPA1 enters after warming the shared image. s3 is the absolute
       final Count, s2 is unused because the guard owns RI sampling. */
scr_absolute_gate:
    mfc0    $s4,$9
    subu    $t0,$s3,$s4
    slti    $t0,$t0,128
    bnez    $t0,.Lrestore
     move   $s5,$s3
scr_absolute_ri:
scr_absolute_operand:
    move    $s2,$zero
    li      $t0,SCR_PRIME | 0x20000000
scr_absolute_prime:
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
    addiu   $t2,$s3,-8
    addiu   $t7,$a3,4            /* Eight more clocks from runway to triplet. */
    reduce  6
    move    $a3,$t7
    .equ    .Labsolute_count, SCR_RUNNER + (.Labsolute_gate_end - scr_runner)
    lui     $t9,SCR_RUNNER>>16
    ori     $t9,$t9,.Labsolute_count & 0xffff
    accu_count_phase_jump $a2

    .balign 32
    .rept 5
    nop
    .endr
.Labsolute_gate_end:
    b       .Labsolute_wait
     nop
.Labsolute_wait:
    mfc0    $t0,$9
    nop
    nop
    subu    $t0,$t0,$t2
    bltz    $t0,.Labsolute_wait
     nop
    b       .Lopen
     nop
    .org scr_runner+SCR_ABSOLUTE_BYTES

    .balign 32
    .globl scr_body, scr_body_ops
scr_body:
    nop                         /* Replaced by MTC0 in the two write arms. */
    .rept SCR_MAX_GAP+2+4
    nop                         /* Holds the adjacent MFC0 and SW. */
    .endr
    or      $v1,$v0,$zero        /* Delayed copy of the same register. */
    ori     $a1,$zero,SCR_TAG
    jr      $ra
     nop
    .org scr_body+SCR_BODY_BYTES
scr_body_ops:
    mtc0    $s3,$9
    mfc0    $v0,$9
    sw      $v0,0($s1)
    sw      $s6,0($s1)           /* Same ledger, value from the page primer. */
    or      $a3,$v0,$zero        /* Same dependency without a bus request. */
    nop

ccr_ops:
    mfc0    $a1,$9               /* The first two destinations are prior reads. */
    or      $a1,$zero,$zero
    mfc0    $a2,$9
    or      $a2,$zero,$zero
    mtc0    $s3,$9
    mtc0    $s3,$11
    mfc0    $v0,$9
    mfc0    $v1,$9
    mfc0    $a3,$9
    mfc0    $a0,$9
    jr      $ra
    ori     $v1,$zero,0x430      /* Fixed absent-middle sentinel at entry. */
    sw      $a0,SCR_EARLY($s0)   /* Spill only in the warmed return path. */
    sw      $a2,SCR_SEED($s0)

    .balign 32
    .globl sce_image, sce_after, sce_pad, sce_pad_end, sce_prime_upper, sce_prime_lower
sce_image:
    /* The original rising BANK bracket precedes this hook. Give
       refresh time to settle, then take a fixed-phase DPC reference.
       The original primer, age gate, JALR and triplets follow it. */
    addiu   $t2,$s5,160
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,1b
     nop
    move    $a0,$a3
    ori     $a3,$zero,2            /* Four clocks to the reference opening. */
    .equ    .Lsce_gate, SCE_CODE + (.Lsce_runway_end - sce_image)
    lui     $t9,SCE_CODE>>16
    ori     $t9,$t9,.Lsce_gate & 0xffff
    accu_count_phase_jump $a2
    .rept 5
    nop
    .endr
.Lsce_runway_end:
    b       .Lsce_pre
     nop
.Lsce_pre:
    move    $a3,$a0
    bal     .Lsce_clock
     addiu  $a0,$s0,SCE_BEFORE
    /* Warm every record line before the final primer. The subject
       and its caller use no other cached data through the close. */
    move    $t0,$s0
    addiu   $t1,$s0,SCE_LIVE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    sync
sce_prime_upper:
    lui     $t0,(SCR_PRIME | 0x20000000)>>16
    .equ    .Lsce_pre_return, SCR_RUNNER + (scr_page_prime - scr_runner) + 8
    lui     $t8,SCR_RUNNER>>16
    ori     $t8,$t8,.Lsce_pre_return & 0xffff
    jr      $t8
sce_prime_lower:
     ori    $t0,$t0,SCR_PRIME & 0xffff

sce_after:
    /* The closing Count triplet has been spilled. Preserve the
       subject registers and let the posted store drain before LW. */
    sw      $s2,SCR_RI($s0)
    sw      $s6,SCR_PRIMED($s0)
    sw      $a0,SCE_REPEAT_LATE($s0)
    .rept 64
    nop
    .endr
sce_pad:
    b       .Lsce_pad_end
     nop
    .rept SCE_PADS-1
    nop
    .endr
sce_pad_end:
.Lsce_pad_end:
    bal     .Lsce_clock
     addiu  $a0,$s0,SCE_AFTER
    .equ    .Lsce_post_return, SCR_RUNNER + (scr_edge_ri_capture - scr_runner) + 8
    lui     $t8,SCR_RUNNER>>16
    ori     $t8,$t8,.Lsce_post_return & 0xffff
    jr      $t8
     nop

.Lsce_clock:
    lui     $t0,0xa410
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    lw      $t4,16($t0)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    sw      $t1,0($a0)
    sw      $t2,4($a0)
    sw      $t3,8($a0)
    sw      $t5,12($a0)
    sw      $t6,16($a0)
    sw      $t7,20($a0)
    jr      $ra
     sw     $t4,24($a0)
    .org sce_image+SCE_RUN_BYTES-SCR_RUN_BYTES

    .globl soa_ops
soa_ops:
    or      $v0,$s6,$zero
    mfc0    $v0,$15
    sw      $s6,0($s3)
    sd      $s6,0($s3)
    sw      $s0,8($s3)
    sw      $s0,0($s3)
    jr      $ra
    ori     $a1,$zero,SCR_TAG
    .set pop
