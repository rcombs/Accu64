#include "dcache_dense_word_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.108.dense_word,"a",@progbits
    .balign 32
    .globl dws_image, dws_loop
    .macro DPM_TAGS offset
    mfc0    $t0,$28
    mfc0    $t1,$29
    .irp    line,0,16,32
    cache   0x05,\line($a0)
    nop
    nop
    mfc0    $t2,$28
    nop
    sw      $t2,\offset+\line/4($s2)
    .endr
    mtc0    $t0,$28
    mtc0    $t1,$29
    .endm

    .macro DWS_PROGRAM image, loop, audio=0, spacing=0, vertical=0, merge=0, edge=0, sweep=0, prefix=0, odd=0, gap=0, midpoint=0, crossing=0, fine=0
\image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    .if \sweep
    lw      $s3,DWT_BYTES($s2)
    addiu   $s4,$zero,16*DWT_PREP_LINES
    lw      $s6,DWS_AGE($s2)
    lw      $s7,DWS_ANCHOR($s2)
    .else
    lw      $s3,DWS_LINES($s2)
    lw      $s6,DWS_AGE($s2)
    lw      $s7,DWS_ANCHOR($s2)
    sll     $s3,$s3,4
    .if \fine
    addiu   $s4,$zero,16*DCF_LINES
    .elseif \audio == 2
    /* Keep the dirty cache footprint and the store PCs fixed as only
       the loop end changes. Match the original five setup slots. */
    addiu   $s4,$zero,16*DWB_PREP_LINES
    .rept 4
    nop
    .endr
    .else
    move    $s4,$s3
    sltiu   $t0,$s4,DWS_CACHE_BYTES
    bnez    $t0,.Lsize\@
     nop
    addiu   $s4,$zero,DWS_CACHE_BYTES
.Lsize\@:
    .endif
    .endif
    lui     $s5,0xa440
    bal     1f
     nop
1:  addiu   $t0,$ra,\image-1b
    .if \crossing == 4
    addiu   $t1,$t0,DPM_ACTIVE_IMAGE_BYTES
    .elseif \crossing == 3
    addiu   $t1,$t0,DPM_IMAGE_BYTES
    .elseif \crossing
    .if \crossing == 2
    .globl dpt_hold_warm_limit
dpt_hold_warm_limit:
    .elseif \crossing == 1
    .globl dpx_warm_limit
dpx_warm_limit:
    .endif
    addiu   $t1,$t0,DPX_IMAGE_BYTES
    .elseif \fine == 2
    addiu   $t1,$t0,DCP_IMAGE_BYTES
    .elseif \fine
    addiu   $t1,$t0,DCF_IMAGE_BYTES
    .elseif \gap
    addiu   $t1,$t0,DVP_GAP_IMAGE_BYTES
    .else
    addiu   $t1,$t0,DWS_IMAGE_BYTES
    .endif
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm\@
     nop
    sync

    /* VR4300 manual §§4.9 and 11.3.2 describe the write-allocate miss
       and the dirty victim's separate writeback. */
    move    $t0,$s1
    addu    $t1,$s1,$s4
    li      $t3,0x6f51a2d3
    .if \crossing >= 3
    /* Load identical donor addresses in every arm before changing the
       state of lines zero and one. Line two is the fixed clean witness. */
    lw      $zero,0($t0)
    lw      $zero,16($t0)
    lw      $zero,32($t0)
    .globl \image\()_donors
\image\()_donors:
    sw      $t3,12($t0)
    sw      $t3,28($t0)
    addiu   $t0,$t0,48
    .endif
.Lprepare\@:
    .if \crossing == 1
    .globl dpx_prepare
dpx_prepare:
    .endif
    sw      $t3,12($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lprepare\@
     nop
    sync
    move    $a0,$s1
    .if \crossing >= 3
    DPM_TAGS DPM_PRE_TAG
    addiu   $a0,$a0,48
    bal     .Ltags\@
     addiu  $a1,$s4,-48
    .else
    bal     .Ltags\@
     move   $a1,$s4
    .endif
    sw      $v0,DWS_PRE_ERRORS($s2)
    sw      $v1,DWS_PRE_FIRST($s2)
    sw      $t3,DWS_PRE_LAST($s2)
    .if \sweep
    lw      $v0,DWT_PAD($s2)
    .endif
    .if \crossing == 1
    .globl dpx_prime
dpx_prime:
    .endif
    lui     $t0,0x2000
    addu    $t0,$s0,$t0
    lw      $t1,4($t0)
    sw      $t1,DWS_PRIME($s2)
    lw      $a3,DWS_WITNESS($s2)
    .if \fine
    b       .Lfine_arm\@
     move   $v1,$a3
    .org \image + (dws_loop - dws_image) - 4
.Lfine_open\@:
    .else
    .if \vertical
    move    $s1,$a3
    lw      $a3,DSV_PHASE($s2)
    /* A short prefix prepares the same sink in every treatment. Its
       index is disjoint from the train. Long runs pass a null sink. */
    lw      $v1,DSV_SINK($s2)
    beqz    $v1,2f
     nop
    sll     $t0,$v1,3
    srl     $t0,$t0,3
    lui     $t1,0x8000
    or      $t0,$t0,$t1
    lw      $t1,0($t0)
2:
    addu    $a1,$s0,$s3
    lw      $s3,DSV_PREFIX($s2)
    sll     $s3,$s3,4
    addu    $s3,$s0,$s3
    .if \prefix || \midpoint
    bal     .Lbank_history\@
    .else
    bal     3f
    .endif
     nop
3:  addiu   $t9,$ra,.Lphasepad\@-3b+20
    .if \midpoint
    lw      $ra,DVP_SYNC_OPEN($s2)
    .endif
    .endif

    .if \crossing
    /* The legacy gate starts after BANK history at CURRENT 190.
       Its first Cause sample can still see the previous pending IRQ.
       The 190/192 labels below are programmed, not sampled. DPR1
       replaces this prelude and joins the same six-clock poll after
       a witnessed low. */
    .if \crossing == 2
    .globl dpt_hold_compare_arm
dpt_hold_compare_arm:
    .elseif \crossing == 1
    .globl dpx_compare_arm,dpx_cause
dpx_compare_arm:
    .endif
    move    $a0,$s0
    lw      $s0,DPX_AFTER_POST($s2)
    .if \crossing == 4
    /* The companion saw CURRENT 190 after a pending compare at 188.
       Prove that Cause goes low before accepting the new 192 compare. */
    mfc0    $t0,$9
    mfc0    $t1,$13
    lw      $t2,16($s5)
    sw      $t0,DPM_FRESH+0($s2)
    sw      $t1,DPM_FRESH+4($s2)
    sw      $t2,DPM_FRESH+8($s2)
    sw      $s7,12($s5)
    mfc0    $t0,$9
    sw      $zero,16($s5)
    sync
    addiu   $t4,$t0,128
1:  mfc0    $t5,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t3,$t1,0x400
    beqz    $t3,2f
     subu   $t3,$t2,$t4
    bltz    $t3,1b
     nop
    b       .Lfailure\@
     nop
2:  sw      $t0,DPM_FRESH+12($s2)
    sw      $t5,DPM_FRESH+16($s2)
    sw      $t2,DPM_FRESH+20($s2)
    sw      $t1,DPM_FRESH+24($s2)
    sync
    .else
    sw      $s7,12($s5)
    sw      $zero,16($s5)
    sync
    .endif
    ori     $t4,$zero,8192
.Ldpx_cause\@:
    .if \crossing == 1
dpx_cause:
    .endif
    mfc0    $t0,$13
    andi    $t1,$t0,0x400
    bnez    $t1,.Ldpx_edge\@
     addiu  $t4,$t4,-1
    bnez    $t4,.Ldpx_cause\@
     nop
    b       .Lfailure\@
     nop
.Ldpx_edge\@:
    mfc0    $t2,$9
    addiu   $t2,$t2,-2
    addiu   $t5,$t2,-3
    move    $t1,$s7
    b       .Ledge\@
     addiu  $t7,$s7,-2
    .else
    .if \audio
    bal     .Laudiohistory\@
     nop
    bnez    $v0,.Lfailure\@
     nop
    .endif

    /* Bracket the public beam transition before the Count-only gate.
       The Default case can take the next eligible steady scanline. */
    .if \vertical
    mfc0    $t5,$9
    .endif
    lw      $t7,16($s5)
    mfc0    $t6,$9
    .if !\vertical
    move    $t5,$t6
    .endif
    lui     $t4,0x0010
    addu    $t4,$t4,$t6
.Lbeam\@:
    mfc0    $t0,$9
    lw      $t1,16($s5)
    mfc0    $t2,$9
    sltiu   $t3,$t1,DWS_MIN_BEAM
    bnez    $t3,.Lnext\@
     sltiu  $t3,$t1,DWS_MAX_BEAM+1
    beqz    $t3,.Lnext\@
     addiu  $t3,$t7,2
    bne     $t3,$t1,.Lnext\@
     nop
    beqz    $s7,.Ledge\@
     nop
    beq     $t1,$s7,.Ledge\@
     nop
.Lnext\@:
    subu    $t3,$t2,$t4
    bgez    $t3,.Lfailure\@
     move   $t7,$t1
    b       .Lbeam\@
     move   $t5,$t0
    .endif
.Ledge\@:
    addu    $t4,$t2,$s6
    move    $s6,$t5
    move    $t5,$t4
    move    $s7,$t2
    move    $t8,$t7
    .if \vertical
    move    $v0,$t1
    .if !\crossing
    move    $a0,$s0
    .endif
    .else
    move    $t9,$t1
    move    $a0,$s0
    addu    $a1,$s0,$s3
    .endif
    lui     $a2,0x1357
    ori     $a2,$a2,0x9bdf
    .if \audio
    /* Place the LEN and STATUS samples outside the fixed store window. */
    addiu   $t4,$t5,-64
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,1b
     nop
    lui     $v1,0xa450
    mfc0    $s1,$9
    lw      $s0,4($v1)
    lw      $s3,12($v1)
    mfc0    $v0,$9
    .endif
.Lgate\@:
    .if \crossing
    /* Align first, then wait in whole CPU/RCP periods. Moving the
       deadline by three Count moves the opening by one period. */
    .elseif \sweep
    b       .Lwalk_gate\@
     nop
    .org \image + DWT_OPEN_OFFSET
.Lwalk_open\@:
    .elseif \audio == 2
    /* The two Count reads are three CPU clocks apart (VR4300 UM
       §6.3.3). The first store is five clocks after the first read.
       Sample in the existing delay slot to preserve the launch. */
    mfc0    $k1,$9
    subu    $t1,$k1,$t5
    bltz    $t1,.Lgate\@
     mfc0   $k0,$9
    .else
    mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,.Lgate\@
     nop
    .endif
    .if \vertical
    .if \midpoint
    accu_count_phase_jump $ra
    .else
    accu_count_phase_jump
    .endif
.Lphasepad\@:
    /* Close the opening triplet immediately before the first store.
       The 3/5 spacing resolves Count's two CPU half-phases. */
    .rept 5
    nop
    .endr
    .if \crossing
1:  mfc0    $t2,$9
    nop
    nop
    subu    $t2,$t2,$t5
    bltz    $t2,1b
     nop
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
    .endif
    .endif
    mfc0    $t0,$9
    .if \crossing >= 3
    /* The first three allocating returns stay in registers through
       the 64-line train. The first pair retains all eight stores.
       Both gap arms join at the same second-issue PC. */
    .globl \image\()_first
\image\()_first:
    sw      $a2,0($a0)
    mfc0    $s4,$9
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    .globl \image\()_gap,\image\()_resume
\image\()_gap:
    b       \image\()_resume
     sw     $a2,12($a0)
    .rept 2 * DPM_GAP_COUNT
    nop
    .endr
\image\()_resume:
    mfc0    $k0,$9
    sw      $a2,16($a0)
    mfc0    $k1,$9
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    addiu   $a0,$a0,32
    b       1f
     sw     $a2,-4($a0)
1:  mfc0    $ra,$9
    sw      $a2,0($a0)
    mfc0    $s0,$9
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    .if \crossing == 4
    mfc0    $a3,$9
    .endif
    sw      $a2,16($a0)
    .if \crossing == 4
    mfc0    $t9,$9
    .endif
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    addiu   $a0,$a0,32
    b       \loop
     sw     $a2,-4($a0)
    .endif
\loop:
    sw      $a2,0($a0)
    .if \merge
    .globl dsm_first_slots, dsm_second_slots
dsm_first_slots:
    .space 27*4,0
    sw      $a2,16($a0)
dsm_second_slots:
    .space 27*4,0
    addiu   $a0,$a0,32
    bne     $a0,$s3,\loop
     nop
    .else
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    .rept \spacing
    nop
    .endr
    .if \edge
    mfc0    $a3,$9
    .endif
    sw      $a2,16($a0)
    .if \edge
    mfc0    $t4,$9
    .endif
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    .if \vertical
    addiu   $a0,$a0,32
    bne     $a0,$s3,\loop
     sw     $a2,-4($a0)
    .else
    sw      $a2,28($a0)
    .rept \spacing
    nop
    .endr
    addiu   $a0,$a0,32
    bne     $a0,$a1,\loop
     nop
    .endif
    .endif
    .if \gap
    b       .Lspaced_tail\@
     nop
    .elseif \odd
    /* The final full pair falls through at the original branch and
       delay-slot PCs. Only the independent witness stamps the last fill. */
    .if \odd == 2
    mfc0    $k0,$9
    .endif
    sw      $a2,0($a0)
    .if \odd == 2
    mfc0    $k1,$9
    .endif
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    .endif
    mfc0    $t1,$9
    .if \fine
    nop
    nop
    mfc0    $s1,$9
    nop
    nop
    mfc0    $v0,$9
    .endif
    .if \midpoint
    .if \crossing < 3
    .if \crossing
    /* At either observation window, the loop bound is inside a
       page. The original midpoint and terminal bounds are aligned. */
    andi    $t2,$a0,0x7ff
    .if \crossing == 2
    .globl dpt_hold_window_branch
dpt_hold_window_branch:
    .endif
    bnez    $t2,.Ldpx_window\@
     nop
    .endif
    beq     $a0,$a1,.Lmidpoint_end\@
     nop
    move    $a3,$t1
    /* The outgoing writes share the dirty-victim write buffer (VR4300
       UM §§4.9 and 12.5.3–4). The long-distance arm waits in registers
       here. SYNC executes as a NOP on VR4300 (UM p. 524). */
    .globl \image\()_post
\image\()_post:
    .if !\crossing
    .globl dpt_post_slots
dpt_post_slots:
    .endif
    nop
    nop
    nop
    mfc0    $t9,$9
    .if !\crossing
    .globl dpt_wait_slot
dpt_wait_slot:
    .endif
.Ldpt_wait_slot\@:
    nop
    .if \crossing
    move    $s3,$s0
    .else
    move    $s3,$a1
    .endif
.Ldpt_successor_open\@:
    mfc0    $k0,$9
    .if !\crossing
    .globl dpt_successor
dpt_successor:
    .endif
    sw      $a2,0($a0)
    mfc0    $k1,$9
    b       \loop+4
     nop
    .endif
.Lmidpoint_end\@:
    .if \crossing == 1
    .globl dpx_terminal
dpx_terminal:
    .endif
    sync
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,16($s5)
    mfc0    $t5,$9
    .if \crossing == 1
    .globl dpx_drain,dpx_drain_result
dpx_drain:
    .endif
    lw      $a2,0($s1)
    /* Scratch telemetry follows both halves, the drain and CURRENT. */
    sw      $a3,DSV_NEXT_CLOSE($s2)
    sw      $t9,DSV_POST_CLOSE($s2)
    sw      $k0,DSV_LAST_OPEN($s2)
    sw      $k1,DSV_LAST_CLOSE($s2)
    sw      $t6,DSV_PRE_STAMP($s2)
    sw      $t7,DSV_PRE_STAMP+4($s2)
    .if \crossing >= 3
    sw      $s4,DPM_RETURN($s2)
    sw      $k0,DPM_RETURN+4($s2)
    sw      $k1,DPM_RETURN+8($s2)
    sw      $ra,DPM_RETURN+12($s2)
    sw      $s0,DPM_RETURN+16($s2)
    addiu   $s4,$zero,16*DPM_LINES
    .elseif \crossing
    sw      $ra,DPX_TAP_OPEN($s2)
    sw      $s4,DPX_TAP_CLOSE($s2)
    .if \crossing == 2
    lw      $s4,DPH_BYTES($s2)
    sw      $s0,DPH_PAD_OPEN($s2)
    sw      $s3,DPH_PAD_CLOSE($s2)
    .else
    .globl dpx_tag_size
dpx_tag_size:
    addiu   $s4,$zero,16*DPX_LINES
    .endif
    .endif
    move    $s3,$v1
    addiu   $v1,$t4,2
    bal     .Lnext_beam\@
     move   $a0,$t3
    move    $v1,$s3
    .if \crossing == 1
dpx_drain_result:
    .endif
    move    $t6,$a2
    mfc0    $t7,$9
    move    $t9,$v0
    .endif
    .if \prefix
    .if !\odd && !\gap
    bne     $a0,$a1,.Lterminal_pair\@
     nop
    .endif
.Lprefix_tail\@:
    .endif
    .if \sweep
    nop
    nop
.Lwalk_close\@:
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    .endif
    .if \midpoint
    /* The split image has already collected the end witnesses. */
    .elseif \vertical
    /* VR4300 UM §§4.9, 11.3.2 and 12.5.3–4. A dirty replacement
       and uncached stores share the four-entry outgoing buffer.
       The Count close and first successor return isolate CPU issue
       from a cost carried to the next external request. */
    .if !\merge && !\edge && !\prefix
    .globl dsv_post_slots, dsv_next_slots
dsv_post_slots:
    .endif
    nop
    nop
    nop
    addiu   $t2,$zero,1
    b       4f
     nop
4:  mfc0    $t9,$9
    .if \edge
    .globl dse_next_slots
dse_next_slots:
    .elseif !\merge && !\prefix
dsv_next_slots:
    .endif
    nop                         /* First allocating SW on the successor. */
    mfc0    $s3,$9
    .rept 7
    nop
    .endr
    mfc0    $s0,$9
    .if \prefix
    mfc0    $ra,$9
    .endif
    sync
    mfc0    $t2,$9
    move    $a2,$s1
    .if \edge
    move    $s1,$t4
    move    $ra,$a3
    .endif
    mfc0    $t3,$9
    lw      $t4,16($s5)
    mfc0    $t5,$9
    lw      $a2,0($a2)
    mfc0    $a3,$9
    /* Publish only after the last timed Count and beam observation. */
    sw      $t6,DSV_PRE_STAMP($s2)
    sw      $t7,DSV_PRE_STAMP+4($s2)
    .if \prefix
    sw      $ra,DVP_SYNC_OPEN($s2)
    addiu   $v1,$t4,2
    bal     .Lnext_beam\@
     move   $a0,$t3
    .endif
    sw      $t9,DSV_POST_CLOSE($s2)
    sw      $s3,DSV_FIRST_CLOSE($s2)
    sw      $s0,DSV_NEXT_CLOSE($s2)
    .if \edge
    sw      $ra,DSV_LAST_OPEN($s2)
    sw      $s1,DSV_LAST_CLOSE($s2)
    .endif
    .if \prefix
    sw      $k0,DSV_LAST_OPEN($s2)
    sw      $k1,DSV_LAST_CLOSE($s2)
    .endif
    move    $t6,$a2
    move    $t7,$a3
    move    $t9,$v0
    .else
    sync
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,16($s5)
    mfc0    $t5,$9
    lw      $t6,0($a3)
    mfc0    $t7,$9
    .endif
    .if \fine
    sw      $k0,DCF_OPEN_1($s2)
    sw      $k1,DCF_OPEN_2($s2)
    sw      $s1,DCF_CLOSE_2($s2)
    sw      $v0,DCF_CLOSE_3($s2)
    sw      $t9,DCF_EDGE_CHECK($s2)
    sw      $v1,DCF_RISE_CAUSE($s2)
    sw      $t8,DCF_POLLS_LEFT($s2)
    .if \fine == 1
    lw      $a2,16($a3)
    sw      $a2,DCF_UNTOUCHED($s2)
    .endif
    lui     $a0,0xa470
    mfc0    $v0,$9
    lw      $a2,16($a0)
    mfc0    $v1,$9
    sw      $v0,DCF_RI_AFTER($s2)
    sw      $v1,DCF_RI_AFTER+4($s2)
    sw      $a2,DCF_RI_AFTER+8($s2)
    lw      $t8,DCF_ARM_BEAM($s2)
    addiu   $t9,$zero,DCF_ANCHOR
    .endif
    .if \sweep
    /* The first untouched dirty victim stays resident through the close. */
    lw      $a2,16($a3)
    sw      $a2,DWT_UNTOUCHED($s2)
    sw      $k0,DWT_OPEN_1($s2)
    sw      $k1,DWT_OPEN_2($s2)
    sw      $v0,DWT_CLOSE_2($s2)
    sw      $v1,DWT_CLOSE_3($s2)
    .endif
    .if \audio
    /* Keep SYNC, the end-beam stamp and ordered read in their original
       order. Use the ordered read's closing timestamp as the outer bound. */
    lui     $s5,0xa450
    lw      $a0,4($s5)
    lw      $a2,12($s5)
    mfc0    $v1,$9
    sw      $s1,DWA_BEFORE($s2)
    sw      $s0,DWA_BEFORE+4($s2)
    sw      $s3,DWA_BEFORE+8($s2)
    sw      $v0,DWA_BEFORE+12($s2)
    sw      $t7,DWA_AFTER($s2)
    sw      $a0,DWA_AFTER+4($s2)
    sw      $a2,DWA_AFTER+8($s2)
    sw      $v1,DWA_AFTER+12($s2)
    .if \audio == 2
    sw      $k1,DWB_GATE_FIRST($s2)
    sw      $k0,DWB_GATE_DELAY($s2)
    .endif
    .endif
    sw      $t8,DWS_PREVIOUS($s2)
    sw      $t9,DWS_BEAM($s2)
    sw      $s6,DWS_EDGE_LO($s2)
    sw      $s7,DWS_EDGE_HI($s2)
    sw      $t0,DWS_OPEN($s2)
    sw      $t1,DWS_CLOSE($s2)
    sw      $t2,DWS_SYNC($s2)
    sw      $t3,DWS_END_LO($s2)
    sw      $t4,DWS_END_BEAM($s2)
    sw      $t5,DWS_END_HI($s2)
    sw      $t7,DWS_ORDERED($s2)
    sw      $t6,DWS_WORD($s2)
    .if \vertical
    beqz    $v1,6f
     lui    $t0,0x2000
    or      $v1,$v1,$t0
    /* Sample backing before returning to C, where unrelated cached
       data accesses can evict the dirty sink. All Count stamps are closed. */
    lw      $t0,0($v1)
    lw      $t1,4($v1)
    lw      $t2,8($v1)
    lw      $t3,12($v1)
    sw      $t0,DSV_SINK_DATA($s2)
    sw      $t1,DSV_SINK_DATA+4($s2)
    sw      $t2,DSV_SINK_DATA+8($s2)
    sw      $t3,DSV_SINK_DATA+12($s2)
6:
    .endif
    .if \fine == 2
    /* A wrapping stream retains its last 512 dirty target lines. */
    subu    $a0,$a1,$s4
    .elseif \sweep || \fine
    move    $a0,$s0
    move    $s4,$s3
    .elseif \crossing == 2
    addiu   $a0,$a1,-16*DPX_LINES
    .else
    .if \audio == 2
    lw      $s4,DWS_LINES($s2)
    sll     $s4,$s4,4
    .endif
    .if \crossing == 1
    .globl dpx_tag_base
dpx_tag_base:
    .endif
    subu    $a0,$a1,$s4
    .endif
    .if \crossing >= 3
    DPM_TAGS DPM_POST_TAG
    .endif
    bal     .Ltags\@
     move   $a1,$s4
    sw      $v0,DWS_POST_ERRORS($s2)
    sw      $v1,DWS_POST_FIRST($s2)
    sw      $t3,DWS_POST_LAST($s2)
    b       .Lreturn\@
     move   $v0,$zero
.Lfailure\@:
    .if \crossing == 1
    .globl dpx_failure
dpx_failure:
    .endif
    addiu   $v0,$zero,1
.Lreturn\@:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

    /* Check every dirty tag without data accesses that could replace
       one of the 512 lines under observation. */
.Ltags\@:
    mfc0    $t6,$28
    mfc0    $t7,$29
    addu    $t1,$a0,$a1
    move    $v0,$zero
    move    $v1,$zero
    lui     $t4,0x01ff
    ori     $t4,$t4,0xff00
    addiu   $t5,$zero,-64
1:  cache   0x05,0($a0)
    srl     $t2,$a0,4
    and     $t2,$t2,$t4
    mfc0    $t3,$28
    ori     $t2,$t2,0xc0
    bnez    $v1,2f
     and    $t8,$t3,$t5
    move    $v1,$t3
2:  xor     $t8,$t8,$t2
    sltu    $t8,$zero,$t8
    addu    $v0,$v0,$t8
    addiu   $a0,$a0,16
    bne     $a0,$t1,1b
     nop
    mtc0    $t6,$28
    mtc0    $t7,$29
    jr      $ra
     nop
    .if \fine
.Lfine_arm\@:
    /* Finish the RI and beam reads before the fixed VI Cause loop. The
       refresh transfer remains enabled throughout the timed store train. */
    lui     $t2,0xa470
    .if \fine == 2
    /* Survey the lines before the compare. Keep the last BANK transition
       and stop polling well before the COMPARE edge. The warm image and
       uncached trace keep the dirty victims resident throughout. */
    mfc0    $t4,$9
    lui     $t5,0x0020
    addu    $t4,$t4,$t5
1:  lw      $t0,16($s5)
    mfc0    $t1,$9
    andi    $t0,$t0,0x3ff
    addiu   $t3,$zero,186
    beq     $t0,$t3,2f
     subu   $t1,$t1,$t4
    bltz    $t1,1b
     nop
    b       .Lfailure\@
     nop
2:  sw      $zero,16($s5)
    sync
    move    $t6,$zero
    mfc0    $s7,$9
    addiu   $s7,$s7,16000
    mfc0    $t4,$9
    lw      $t5,16($t2)
3:  mfc0    $t0,$9
    lw      $t1,16($t2)
    mfc0    $t3,$9
    xor     $t7,$t1,$t5
    srl     $t7,$t7,16
    andi    $t7,$t7,1
    beqz    $t7,4f
     nop
    sw      $t4,DCP_BANK_LO($s2)
    sw      $t3,DCP_BANK_HI($s2)
    sw      $t5,DCP_BANK_OLD($s2)
    sw      $t1,DCP_BANK_NEW($s2)
4:  move    $t4,$t0
    move    $t5,$t1
    bnez    $t6,5f
     nop
    lw      $t7,16($s5)
    andi    $t7,$t7,0x3ff
    addiu   $t0,$zero,190
    beq     $t7,$t0,6f
     subu   $t7,$t3,$s7
    bltz    $t7,3b
     nop
    b       .Lfailure\@
     nop
6:
    addiu   $t6,$t3,2200
5:
    subu    $t7,$t3,$t6
    bltz    $t7,3b
     nop
    lw      $s1,DCP_DELAY($s2)
    .endif
    mfc0    $t0,$9
    lw      $t1,16($t2)
    mfc0    $t3,$9
    sw      $t0,DCF_RI_BEFORE($s2)
    sw      $t3,DCF_RI_BEFORE+4($s2)
    sw      $t1,DCF_RI_BEFORE+8($s2)
    lw      $t0,16($s5)
    sw      $t0,DCF_ARM_BEAM($s2)
    mfc0    $t0,$13
    andi    $t1,$t0,0x400
    bnez    $t1,.Lfailure\@
     sw     $t0,DCF_CLEAR_CAUSE($s2)
    lw      $s6,DCF_ORIGIN($s2)
    lw      $v0,DCF_JUMP($s2)
    move    $a0,$s0
    addu    $a1,$s0,$s3
    li      $a2,0x13579bdf
    li      $t8,DCF_POLL_LIMIT
    /* The phase macro targets the third Count of an eight-clock
       triplet. Here the first Count is phase 5 and Cause follows it. */
    bal     1f
     ori    $a3,$zero,1
1:  addiu   $t9,$ra,.Lfine_phase\@-1b-8
    accu_count_phase_jump $s6
    .rept 5
    nop
    .endr
    b       .Lfine_phase\@
     nop
.Lfine_phase\@:
    mfc0    $k0,$9
.Lfine_irq\@:
    /* The COMPARE interrupt is the only unmasked MI source. Keep the
       six-clock cadence phase-locked to DPC. The Count at +5 from
       Cause also identifies the previous low sample exactly one loop
       earlier. A negative countdown exits the same branch on timeout. */
    mfc0    $t3,$13
    addiu   $t8,$t8,-1
    sll     $t4,$t3,21
    or      $t4,$t4,$t8
    bgez    $t4,.Lfine_irq\@
     mfc0   $s7,$9
    bltz    $t8,.Lfailure\@
     nop
    mfc0    $t9,$9
    addiu   $s6,$s7,-3
    move    $a3,$v1
    .if \fine == 2
    /* Three clocks per turn, plus the branch and its delay slot.
       The following NOP runway chooses the individual CPU clock. */
    beqz    $s1,2f
     nop
1:  addiu   $s1,$s1,-1
    bnez    $s1,1b
     nop
2:
    .endif
    jr      $v0
     move   $v1,$t3
    .rept DCF_PAD_CLOCKS
    nop
    .endr
    .globl \image\()_pad_end
\image\()_pad_end:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    b       .Lfine_open\@
     nop
    .endif
    .if \sweep
    /* Retain the last priming read and the legacy timed instruction PCs.
       The two earlier half-rate Count samples are 3/5 clocks apart. */
.Lwalk_gate\@:
    mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,.Lwalk_gate\@
     nop
    jr      $v0
     nop
    .space  DWT_MAX_PAD*4,0
    .globl dwt_pad_end
dwt_pad_end:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    b       .Lwalk_open\@
     nop
    .endif
    .if \audio
.Laudiohistory\@:
    /* Observe two preceding public LEN edges, away from the opening.
       At DACRATE 1520, two stereo samples are about 2931 Count
       (see the physical DAC clock control in docs/ai.md). */
    addiu   $t9,$s7,-8
    mfc0    $t6,$9
    lui     $t4,0x0020
    addu    $t6,$t6,$t4
1:  lw      $t0,16($s5)
    andi    $t0,$t0,0x3fe
    beq     $t0,$t9,2f
     mfc0   $t3,$9
    subu    $t3,$t3,$t6
    bltz    $t3,1b
     nop
    jr      $ra
     addiu  $v0,$zero,1
2:  lui     $t0,0xa450
    addiu   $t6,$t3,7200
    addiu   $t8,$s2,DWA_HISTORY
    addiu   $t9,$t8,24
    mfc0    $t5,$9
    lw      $t1,4($t0)
3:  mfc0    $t3,$9
    lw      $t2,4($t0)
    mfc0    $t4,$9
    beq     $t2,$t1,4f
     nop
    sw      $t5,0($t8)
    sw      $t4,4($t8)
    sw      $t2,8($t8)
    move    $t1,$t2
    addiu   $t8,$t8,12
    beq     $t8,$t9,5f
     nop
4:  subu    $t7,$t4,$t6
    bltz    $t7,3b
     move   $t5,$t3
5:  jr      $ra
     move   $v0,$zero
    .endif
    .if \prefix || \midpoint
    .if \prefix && !\odd && !\gap
    /* The independent witness stops the unobserved body one pair early.
       Its final pair brackets acceptance of the last allocating SW.
       The ordinary arm issues the entire prefix in the unchanged body. */
.Lterminal_pair\@:
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    mfc0    $k0,$9
    sw      $a2,16($a0)
    mfc0    $k1,$9
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    addiu   $a0,$a0,32
    b       1f
     sw     $a2,-4($a0)
1:  mfc0    $t1,$9
    b       .Lprefix_tail\@
     nop
    .endif

    /* The next CURRENT transition belongs to this same launch. The
       independent line survey supplies the interval to earlier edges. */
.Lnext_beam\@:
    lui     $t6,1
    addu    $t6,$t6,$a0
1:  mfc0    $t7,$9
    lw      $s1,16($s5)
    andi    $s1,$s1,0x3fe
    beq     $s1,$v1,2f
     mfc0   $s1,$9
    subu    $s1,$s1,$t6
    bltz    $s1,1b
     move   $a0,$t7
    b       .Lfailure\@
     nop
2:  sw      $a0,DVP_NEXT_BEAM($s2)
    sw      $s1,DVP_NEXT_BEAM+4($s2)
    sw      $v1,DVP_NEXT_BEAM+8($s2)
    jr      $ra
     move   $v1,$zero

    /* Observe BANK from seven to one scanlines before the opening. Retain
       the last observed transition and closing read. The ordinary beam
       gate follows, with no RI traffic during dirty allocation. */
.Lbank_history\@:
    .if \gap
    /* Leave one line for odd visits and two lines for even visits. */
    addiu   $s3,$s3,-16
    andi    $t0,$s3,16
    subu    $s3,$s3,$t0
    .elseif \odd
    addiu   $s3,$s3,-16
    .else
    lw      $t0,DVP_TERMINAL($s2)
    sll     $t0,$t0,5
    subu    $s3,$s3,$t0
    .endif
    mfc0    $t4,$9
    lui     $t3,0x0010
    addu    $t4,$t4,$t3
    addiu   $t3,$s7,-14
1:  lw      $t0,16($s5)
    beq     $t0,$t3,2f
     mfc0   $t1,$9
    subu    $t1,$t1,$t4
    bltz    $t1,1b
     nop
    b       .Lfailure\@
     nop
2:  lui     $t9,0xa470
    move    $v0,$zero
    move    $v1,$zero
    move    $k0,$zero
    mfc0    $t5,$9
    lw      $t6,16($t9)
    andi    $t0,$t6,0xffff
    mfc0    $t7,$9
    addiu   $t3,$s7,-2
3:  mfc0    $t0,$9
    lw      $t1,16($t9)
    xor     $t2,$t6,$t1
    mfc0    $t7,$9
    srl     $t2,$t2,16
    andi    $t2,$t2,1
    beqz    $t2,5f
     move   $t6,$t1
    move    $v0,$t5
    move    $v1,$t7
    move    $k0,$t1
5:  move    $t5,$t0
    lw      $t2,16($s5)
    beq     $t2,$t3,4f
     mfc0   $t2,$9
    subu    $t2,$t2,$t4
    bltz    $t2,3b
     nop
    b       .Lfailure\@
     nop
4:  sw      $v0,DVP_BANK_EDGE($s2)
    sw      $v1,DVP_BANK_EDGE+4($s2)
    sw      $k0,DVP_BANK_EDGE+8($s2)
    sw      $t5,DVP_BANK_END($s2)
    sw      $t7,DVP_BANK_END+4($s2)
    sw      $t6,DVP_BANK_END+8($s2)
    sync
    move    $k0,$zero
    move    $k1,$zero
    jr      $ra
    .if \midpoint
     lw     $v1,DSV_SINK($s2)
    .elseif \gap
     lw     $v1,DVP_GAP_ENTRY($s2)
    .else
     move   $v1,$zero
    .endif
    .endif
    .if \crossing && \crossing < 3
.Ldpx_window\@:
    /* Rejoin at the midpoint after the early window, or finish the
       train after the later window. Each eight-line window uses the
       same PCs, data stores and fixed two-slot Count apertures.
       Only the selected allocation replaces its NOPs with taps. */
    .if \crossing == 2
    /* Same window entry and tap PCs for every cut. Skip a fixed
       portion of a register-only pad. Each step is two RCP periods
       (six Count), preserving the physical issue phase. */
    .globl dpt_hold_shift,dpt_hold_pad_end
dpt_hold_shift:
    b       dpt_hold_pad_end
     mfc0   $s0,$9
    .rept (DPH_SHIFT_STEPS - 1) * DPH_SHIFT_CLOCKS
    nop
    .endr
dpt_hold_pad_end:
    .globl dpt_hold_taps
dpt_hold_taps:
    .set .Ldpx_first\@,1
    .set .Ldpx_pairs\@,DPH_WINDOW / 2
    .else
    andi    $t2,$a0,0x800
    beqz    $t2,1f
     addiu  $s3,$a1,-2048
    move    $s3,$a1
1:
    .globl dpx_taps
dpx_taps:
    .set .Ldpx_first\@,0
    .set .Ldpx_pairs\@,4
    .endif
    .rept .Ldpx_pairs\@
    .if .Ldpx_first\@
    mfc0    $s3,$9
    .set .Ldpx_first\@,0
    .else
    nop
    .endif
    sw      $a2,0($a0)
    nop
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    nop
    sw      $a2,16($a0)
    nop
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    addiu   $a0,$a0,32
    b       2f
     sw     $a2,-4($a0)
2:
    .endr
    .if \crossing == 2
    /* A patched branch in the slot before the next allocation reaches
       this epilogue. No data or device access was added to the prefix. */
    .globl dpt_hold_terminal
dpt_hold_terminal:
    mfc0    $t1,$9
    b       .Lmidpoint_end\@
     nop
    .else
    b       \loop
     nop
    .globl dpx_tap_words
dpx_tap_words:
    mfc0    $ra,$9
    mfc0    $s4,$9
    .endif
    .elseif \midpoint && !\crossing
.Ldpt_wait\@:
    addiu   $t4,$t9,DPT_DWELL_COUNT
1:  mfc0    $t5,$9
    subu    $t5,$t5,$t4
    bltz    $t5,1b
     nop
    b       .Ldpt_successor_open\@
     nop
    .endif
    .if \gap
    /* Every variant has a fixed final SW PC. The even cuts need one
       more dirty line after the full pairs. Use the same branch and
       NOP sled for every gap, including the zero-NOP control.
       VR4300 UM §§4.9 and 11.3.2 describe the dirty buffer and refill. */
.Lspaced_tail\@:
    addiu   $t2,$a1,-16
    beq     $a0,$t2,2f
     nop
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    addiu   $a0,$a0,16
2:  jr      $v1
     nop
    .rept 2*DVP_GAP_MAX_COUNT
    nop
    .endr
    .globl \image\()_gap_end
\image\()_gap_end:
    .if \gap == 2
    mfc0    $k0,$9
    .else
    nop
    .endif
    sw      $a2,0($a0)
    .if \gap == 2
    mfc0    $k1,$9
    .else
    nop
    .endif
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    mfc0    $t1,$9
    b       .Lprefix_tail\@
     move   $v1,$zero
    .org \image + DVP_GAP_IMAGE_BYTES
    .elseif \crossing == 4
    .org \image + DPM_ACTIVE_IMAGE_BYTES
    .elseif \crossing == 3
    .org \image + DPM_IMAGE_BYTES
    .elseif \crossing
    .org \image + DPX_IMAGE_BYTES
    .if \crossing == 2
    .globl dpt_hold_fresh_gate,dpt_hold_fresh_warm
dpt_hold_fresh_gate:
    /* The caller scheduled 188 before BANK history. Witness that
       pending interrupt at 190, then acknowledge it well before 192.
       Publish the low witness before waiting for the next rising edge. */
    lw      $s0,DPX_AFTER_POST($s2)
    mfc0    $t0,$9
    mfc0    $t1,$13
    lw      $t2,16($s5)
    sw      $t0,DPR_PRIOR_COUNT($s2)
    sw      $t1,DPR_PENDING($s2)
    sw      $t2,DPR_PRIOR_BEAM($s2)
    sw      $s7,12($s5)
    mfc0    $t0,$9
    sw      $zero,16($s5)
    sync
    addiu   $t4,$t0,128
1:  mfc0    $t5,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t3,$t1,0x400
    beqz    $t3,2f
     subu   $t3,$t2,$t4
    bltz    $t3,1b
     nop
    sw      $t0,DPR_ACK($s2)
    sw      $t5,DPR_CLEAR_LO($s2)
    sw      $t1,DPR_CLEAR_CAUSE($s2)
    .globl dpt_hold_fresh_failed,dpt_hold_fresh_rise
dpt_hold_fresh_failed:
    b       .Lfailure\@
     sw     $t2,DPR_CLEAR_HI($s2)
2:  sw      $t0,DPR_ACK($s2)
    sw      $t5,DPR_CLEAR_LO($s2)
    sw      $t1,DPR_CLEAR_CAUSE($s2)
    sw      $t2,DPR_CLEAR_HI($s2)
    sync
dpt_hold_fresh_rise:
    b       .Ldpx_cause\@
     ori    $t4,$zero,8192
    .org \image + DPR_IMAGE_BYTES
dpt_hold_fresh_warm:
    addiu   $t1,$t0,DPR_IMAGE_BYTES
    .endif
    .elseif \fine == 2
    .org \image + DCP_IMAGE_BYTES
    .elseif \fine
    .org \image + DCF_IMAGE_BYTES
    .else
    .org \image + DWS_IMAGE_BYTES
    .endif
    .if \sweep
    /* Patch the next fixed slot into a Count close. Both short closes
       take the same branch and delay slot to the remaining stamps. */
    .globl dwt_close_one,dwt_close_two
dwt_close_one:
    mfc0    $t1,$9
    .word   0x10000000 | (((.Lwalk_close\@ - (\loop + 24)) / 4) & 0xffff)
    nop
dwt_close_two:
    mfc0    $t1,$9
    .word   0x10000000 | (((.Lwalk_close\@ - (\loop + 40)) / 4) & 0xffff)
    nop
    .endif
    .if \midpoint && !\crossing
    .globl dpt_wait_branch
dpt_wait_branch:
    .word 0x10000000 | (((.Ldpt_wait\@ - (dpt_wait_slot + 4)) / 4) & 0xffff)
    .endif
    .endm

    DWS_PROGRAM dws_image,dws_loop

    .pushsection .rodata.dcf_image,"a",@progbits
    .balign 32
    .globl dcf_image,dcf_loop
    DWS_PROGRAM dcf_image,dcf_loop,0,0,0,0,0,0,0,0,0,0,0,1
    .globl dcf_pad_end
    .set dcf_pad_end,dcf_image_pad_end
    .popsection

    .pushsection .rodata.dcp_image,"a",@progbits
    .balign 32
    .globl dcp_image,dcp_loop
    DWS_PROGRAM dcp_image,dcp_loop,0,0,0,0,0,0,0,0,0,0,0,2
    .popsection

    .pushsection .rodata.accu64.after_scopes.final.108.dense_word_phase,"a",@progbits
    .balign 32
    .globl dwt_image,dwt_loop
    DWS_PROGRAM dwt_image,dwt_loop,0,0,0,0,0,1
    .popsection

    .balign 32
    .globl dwa_image, dwa_loop
    DWS_PROGRAM dwa_image,dwa_loop,1
    .pushsection .rodata.dwb_image,"a",@progbits
    .balign 32
    .globl dwb_image, dwb_loop
    DWS_PROGRAM dwb_image,dwb_loop,2
    .if (dwb_loop - dwb_image) != (dwa_loop - dwa_image)
    .error "DWA1 prefix must share the first store PC"
    .endif
    .popsection

    .balign 32
    .globl dwo_spaced_image, dwo_spaced_loop
    DWS_PROGRAM dwo_spaced_image,dwo_spaced_loop,0,DWO_SPACING
    .balign 32
    .globl dsv_image, dsv_loop
    DWS_PROGRAM dsv_image,dsv_loop,0,0,1
    .pushsection .rodata.accu64.after_scopes.final.108.dirty_vertical_prefix,"a",@progbits
    .balign 32
    .globl dvp_image, dvp_loop
    DWS_PROGRAM dvp_image,dvp_loop,0,0,1,0,0,0,1
    .balign 32
    .globl dvp_odd_image, dvp_odd_loop
    DWS_PROGRAM dvp_odd_image,dvp_odd_loop,0,0,1,0,0,0,1,1
    .balign 32
    .globl dvp_odd_stamp_image
    DWS_PROGRAM dvp_odd_stamp_image,.Ldvp_odd_stamp_loop,0,0,1,0,0,0,1,2
    .balign 32
    .globl dvp_gap_image, dvp_gap_loop
    DWS_PROGRAM dvp_gap_image,dvp_gap_loop,0,0,1,0,0,0,1,0,1
    .balign 32
    .globl dvp_gap_stamp_image
    DWS_PROGRAM dvp_gap_stamp_image,.Ldvp_gap_stamp_loop,0,0,1,0,0,0,1,0,2
    .popsection
    .balign 32
    .globl dsm_image, dsm_loop
    DWS_PROGRAM dsm_image,dsm_loop,0,0,1,1
    .balign 32
    .globl dse_image, dse_loop
    DWS_PROGRAM dse_image,dse_loop,0,0,1,0,1
    .globl dsv_burst_words, dsv_successor_words
dsv_burst_words:
    sw      $a2,0($v1)
    sw      $a2,4($v1)
    sw      $a2,8($v1)
dsv_successor_words:
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    sw      $a2,16($a0)
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    sw      $a2,28($a0)
    .globl dsm_hit_words
dsm_hit_words:
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    sw      $a2,28($a0)
    sw      $a2,4($v1)
    sw      $a2,8($v1)
    sw      $a2,12($v1)
    sw      $a2,4($v1)
    sw      $a2,8($v1)
    sw      $a2,12($v1)
    .pushsection .rodata.accu64.after_scopes.final.108.dirty_posted_train,"a",@progbits
    .balign 32
    .globl dpt_image,dpt_loop
    DWS_PROGRAM dpt_image,dpt_loop,0,0,1,0,0,0,0,0,0,1
    .popsection
    .pushsection .rodata.accu64.after_scopes.final.108.dirty_train_crossing,"a",@progbits
    .balign 32
    .globl dpx_image,dpx_loop
    DWS_PROGRAM dpx_image,dpx_loop,0,0,1,0,0,0,0,0,0,1,1
    .popsection
    .pushsection .rodata.accu64.after_scopes.final.108.dirty_train_crossing,"a",@progbits
    .balign 32
    .globl dpt_hold_image,dpt_hold_loop
    DWS_PROGRAM dpt_hold_image,dpt_hold_loop,0,0,1,0,0,0,0,0,0,1,2
    .globl dpe_save_open
dpe_save_open:
    move    $ra,$t0
    .balign 32
    .globl dpt_mixed_image
    DWS_PROGRAM dpt_mixed_image,.Ldpt_mixed_loop,0,0,1,0,0,0,0,0,0,1,3
    .balign 32
    .globl dpt_active_image
    DWS_PROGRAM dpt_active_image,.Ldpt_active_loop,0,0,1,0,0,0,0,0,0,1,4
    .popsection
    .set pop

#include "dcache_posted_admission_program.inc"
