#include "rdram/ri_pending_boundary_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_pending_boundary,"a",@progbits
    .balign 32
    .globl rpn_image, rpn_end, rpn_start_owner, rpn_release, rpn_load
    .globl rpn_anchor_start, rpn_external_epoch

    .macro rpn_stamp
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    .rept 4
    nop
    .endr
    mfc0    $t2,$9
    .endm

    .macro rpn_stamps offset
    sw      $t0,\offset($a0)
    sw      $t1,\offset+4($a0)
    sw      $t2,\offset+8($a0)
    .endm

    .macro rpn_wait deadline
.Lwait\@:
    mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,.Lwait\@
     nop
    .endm

    .macro rpn_edge offset,falling=0
    sru_refresh_poll 1024,\falling
    sw      $v0,\offset($a0)
    beqz    $v1,.Lretry
     sw     $t7,\offset+4($a0)
    lw      $t0,16($t9)
    sw      $t0,\offset+8($a0)
    .endm

    .macro rpn_gate
    li      $t9,RPN_CODE
    addiu   $t9,$t9,.Lgate\@-rpn_image
    move    $a3,$s3
    accu_count_phase_jump $at
    .rept 5
    nop
    .endr
.Lgate\@:
    b       .Lstamp\@
     nop
.Lstamp\@:
    rpn_stamp
    nop
    .endm

rpn_image:
    sd      $s0,RPN_SAVE($a0)
    sd      $s1,RPN_SAVE+8($a0)
    sd      $s2,RPN_SAVE+16($a0)
    sd      $s3,RPN_SAVE+24($a0)
    sd      $s4,RPN_SAVE+32($a0)
    sd      $s5,RPN_SAVE+40($a0)
    sd      $s6,RPN_SAVE+48($a0)
    sd      $s7,RPN_SAVE+56($a0)
    li      $t0,RPN_CODE
    addiu   $t1,$t0,rpn_end-rpn_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,RPN_SAVE+64
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop

    lw      $s4,RPN_TARGET($a0)
    lw      $s5,RPN_AGE($a0)
    lw      $s6,RPN_PATH($a0)
    lw      $s7,RPN_PRIME($a0)
    lw      $at,RPN_ORIGIN($a0)
    lw      $s3,RPN_PHASE($a0)
rpn_anchor_start:
    sync
    ori     $a1,$zero,12
.Lanchors:
    rpn_edge RPN_EDGES
    /* Approach each following edge from a quiet interval. The bounded
       retry changes the start of polling before either requester runs. */
    addiu   $s0,$t7,2752
    sll     $t1,$a1,2
    subu    $s0,$s0,$t1
    rpn_wait $s0
    rpn_edge RPN_EDGES+12,1
    addiu   $s0,$t7,2752
    sll     $t1,$a1,2
    subu    $s0,$s0,$t1
    rpn_wait $s0
    rpn_edge RPN_EDGES+24
    /* Compute the midpoint using deltas to keep the Count wrap valid. */
    lw      $t0,RPN_EDGES($a0)
    lw      $t1,RPN_EDGES+4($a0)
    subu    $t1,$t1,$t0
    srl     $t1,$t1,1
    addu    $s0,$t0,$t1
    lw      $t0,RPN_EDGES+12($a0)
    lw      $t1,RPN_EDGES+16($a0)
    subu    $t1,$t1,$t0
    srl     $t1,$t1,1
    addu    $s1,$t0,$t1
    subu    $t1,$t7,$v0
    srl     $t1,$t1,1
    addu    $s2,$v0,$t1
    subu    $t0,$s2,$s1
    subu    $s1,$s1,$s0
    addiu   $t0,$t0,-2900
    addiu   $t1,$s1,-2900
    sltiu   $t0,$t0,151
    sltiu   $t1,$t1,151
    and     $t0,$t0,$t1
    bnez    $t0,.Llocked
     nop
.Lretry:
    /* Acquire a fresh reference before arming either requester if one
       of the quiet observations spans more than one calibrated interval. */
    lw      $t0,RPN_REJECTS($a0)
    addiu   $a1,$a1,-1
    addiu   $t0,$t0,1
    bnez    $a1,.Lanchors
     sw     $t0,RPN_REJECTS($a0)
    b       .Lbad
     nop
.Llocked:
    addu    $s2,$s2,$s1
    sw      $s2,RPN_EPOCH($a0)

    ori     $t0,$zero,RPN_PATH_EDGE
    beq     $s6,$t0,.Ledge_only
     addiu  $s0,$s2,-272

    /* Last uncached read before the selected CPU demand. The active
       path uses only the guarded addresses and the pre-warmed trace. */
    rpn_wait $s0
    mfc0    $t0,$9
    lw      $t1,0($s7)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    rpn_stamps RPN_PRIMED

    addiu   $s0,$s2,-192
    lui     $s7,0xa404
    ori     $a2,$zero,RPN_OWNER_BYTES-1
    rpn_wait $s0
    rpn_gate
rpn_start_owner:
    sw      $a2,8($s7)          /* NOP in the empty-owner visits. */
    mfc0    $t3,$9
    rpn_stamps RPN_OWNER
    sw      $t3,RPN_OWNER+12($a0)

    addiu   $s0,$s2,-152
    ori     $a2,$zero,1
    rpn_wait $s0
    rpn_gate
rpn_release:
    sw      $a2,16($s7)         /* NOP in the matched parked visits. */
    mfc0    $t3,$9
    rpn_stamps RPN_RELEASE
    sw      $t3,RPN_RELEASE+12($a0)

    ori     $t0,$zero,RPN_PATH_SP_ONLY
    beq     $s6,$t0,.Lpoll
     addu   $s5,$s5,$s2
    addiu   $s5,$s5,-30
    rpn_wait $s5
    rpn_gate
rpn_load:
    lw      $v1,0($s4)          /* Replaced with OR v1,zero,zero in the dry visit. */
    or      $v1,$v1,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    .rept 4
    nop
    .endr
    mfc0    $t5,$9
    rpn_stamps RPN_OPEN
    sw      $t3,RPN_CLOSE($a0)
    sw      $t4,RPN_CLOSE+4($a0)
    sw      $t5,RPN_CLOSE+8($a0)
    beqz    $s6,.Lsuccess
     sw     $v1,RPN_VALUE($a0)

.Lpoll:
    /* Only CPU Count and Cause from this checkpoint onward. A marker
       that already arrived leaves the lower observation bound open. */
    move    $t6,$zero
    move    $v1,$zero
    addiu   $s0,$s2,768
3:  mfc0    $t7,$9
    mfc0    $a2,$13
    nop
    mfc0    $t8,$9
    andi    $v0,$a2,0x400
    bnez    $v0,4f
     subu   $t9,$t8,$s0
    ori     $v1,$zero,1
    bltz    $t9,3b
     move   $t6,$t7
    b       .Lbad
     nop
4:  sw      $t6,RPN_IRQ($a0)
    sw      $t8,RPN_IRQ+4($a0)
    sw      $v1,RPN_HAVE_IRQ_LO($a0)
    b       .Lsuccess
     sw     $a2,RPN_CAUSE($a0)

.Ledge_only:
    /* Quiet witness with one programmed RI read. The timed SP and
       CPU visits omit this observer. Reciprocal cuts retain the
       observed bit and the full transaction bracket. */
    addu    $s0,$s2,$s5
    rpn_wait $s0
    lui     $t9,0xa470
    mfc0    $t0,$9
    lw      $t2,16($t9)
    mfc0    $t1,$9
    rpn_stamps RPN_WITNESS

.Lsuccess:
    b       .Lreturn
     move   $v0,$zero
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,RPN_SAVE($a0)
    ld      $s1,RPN_SAVE+8($a0)
    ld      $s2,RPN_SAVE+16($a0)
    ld      $s3,RPN_SAVE+24($a0)
    ld      $s4,RPN_SAVE+32($a0)
    ld      $s5,RPN_SAVE+40($a0)
    ld      $s6,RPN_SAVE+48($a0)
    ld      $s7,RPN_SAVE+56($a0)
    jr      $ra
     nop

/* The guarded arm supplies an epoch projected from an independently
 * bracketed rising edge. It enters the original launch and poll path. */
rpn_external_epoch:
    sync
    lw      $s2,RPN_EPOCH($a0)
    b       .Llocked
     move   $s1,$zero
    .balign 32
rpn_end:

    .balign 16
    .globl rpn_rsp,rpn_rsp_offer_entry,rpn_rsp_tap_entry,rpn_rsp_offer,rpn_rsp_tap,rpn_rsp_break,rpn_rsp_end
rpn_rsp:
    sw      $1,RPN_RSP_SAVE($zero)
    sw      $2,RPN_RSP_SAVE+4($zero)
    sw      $3,RPN_RSP_SAVE+8($zero)
    sw      $4,RPN_RSP_SAVE+12($zero)
    sw      $5,RPN_RSP_SAVE+16($zero)
    sw      $6,RPN_RSP_SAVE+20($zero)
    lw      $1,RPN_RSP_SOURCE($zero)
    lw      $2,RPN_RSP_ENTER($zero)
    lw      $3,RPN_RSP_OBSERVE($zero)
    ori     $4,$zero,RPN_RSP_FOLLOW
    ori     $5,$zero,7
    ori     $6,$zero,0x10        /* SET_INTR, used for the separate marker. */
    jr      $2
     nop
    .rept RPN_OFFER_SLOTS
    nop
    .endr
rpn_rsp_offer_entry:
    mtc0    $4,$0
    mtc0    $1,$1
rpn_rsp_offer:
    mtc0    $5,$2
    jr      $3
     nop
    .rept RPN_TAP_SLOTS
    nop
    .endr
rpn_rsp_tap_entry:
rpn_rsp_tap:
    lw      $5,RPN_RSP_FOLLOW($zero)
    sw      $5,RPN_RSP_WORD($zero)
    mtc0    $6,$4
    lw      $1,RPN_RSP_SAVE($zero)
    lw      $2,RPN_RSP_SAVE+4($zero)
    lw      $3,RPN_RSP_SAVE+8($zero)
    lw      $4,RPN_RSP_SAVE+12($zero)
    lw      $5,RPN_RSP_SAVE+16($zero)
    lw      $6,RPN_RSP_SAVE+20($zero)
    nop
    nop
rpn_rsp_break:
    break
     nop
rpn_rsp_end:
    .set pop
