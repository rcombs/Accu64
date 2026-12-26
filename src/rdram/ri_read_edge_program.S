#include "ri_anchor_service_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_read_edge_image,"a",@progbits
    .balign 32
    .globl rre_image, rre_body, rre_end, rre_poll, rre_poll_lw, rre_shot, rre_shot_lw

    .macro local reg,label
    lui     \reg,(RRE_CODE >> 16)
    ori     \reg,\reg,(RRE_CODE & 0xffff)+(\label-rre_image)
    .endm

    .macro warm from,to,limit
    local   $t0,\from
    .ifnb \limit
    .globl \limit
\limit:
    .endif
    local   $t1,\to
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    .endm

    .macro tags ip,dp
    li      $t0,RRE_CODE+RRE_I_FIRST
    addiu   $t1,$t0,32*RRE_I_LINES
    addiu   $t2,$a0,\ip
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)
    li      $t0,RRE_DATA
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\dp($a0)
    .endm

    .macro gate target
1:  mfc0    $t0,$9
    subu    $t0,$t0,\target
    bltz    $t0,1b
     nop
    .endm

rre_image:
    mfc0    $t8,$28
    mfc0    $t9,$29
    sw      $t8,RRE_SAVED($a0)
    sw      $t9,RRE_SAVED+4($a0)
    warm    rre_image,.Lbody_end
    warm    .Lphase_gate,rre_end,rre_anchor_warm_limit
    li      $t0,RRE_DATA
    lw      $t1,0($t0)
    tags    RRE_IPRE,RRE_DPRE
    /* Compensate for the stable low read's service time so the next
       read opens after 17 Count in either phase. */
    lui     $t9,0xa470
    lui     $t3,1
    ori     $t2,$zero,2048
    ori     $a2,$zero,13
    move    $v0,$zero
    move    $v1,$zero
    .globl rre_anchor_lw,rre_anchor_mask,rre_anchor_branch,rre_anchor_pad,rre_anchor_seen,rre_anchor_redirect
.Lanchor_read:
    mfc0    $t6,$9
rre_anchor_lw:
    lw      $t4,16($t9)
    addiu   $t2,$t2,-1
rre_anchor_mask:
    and     $t4,$t4,$t3
    mfc0    $t7,$9
rre_anchor_branch:
    bnez    $t4,.Lanchor_high
     mfc0   $t8,$9
    subu    $t0,$t7,$t6
    beq     $t0,$a2,.Lanchor_next
     move   $v0,$t6
rre_anchor_pad:
    nop
    nop
.Lanchor_next:
    bnez    $t2,.Lanchor_read
rre_anchor_seen:
     ori    $v1,$zero,1
    b       .Lanchor_timeout
     nop
.Lanchor_high:
    bnez    $v1,.Lanchor_done
     nop
    bnez    $t2,.Lanchor_read
     nop
.Lanchor_timeout:
    move    $v0,$t7
    move    $v1,$zero
.Lanchor_done:
rre_anchor_redirect:
    local   $t0,.Lanchor_validate
    jr      $t0
     nop
.Lanchor_return:
    sw      $v0,RRE_ANCHOR($a0)
    sw      $t7,RRE_ANCHOR+4($a0)
    sw      $v1,RRE_ANCHOR+8($a0)
    move    $v0,$a1
    lw      $t0,RRE_AGE($a0)
    /* Keep the opening age near the old half-only gate by allowing
       for the longer phase dispatch before the Count triplet. */
    addiu   $t0,$t0,-RRE_PHASE_GATE_LEAD
    addu    $a1,$t7,$t0
    lw      $a2,RRE_ADDR0($a0)
    lw      $v1,RRE_ADDR1($a0)
    lw      $a3,RRE_PHASE($a0)
    lui     $t8,1
    gate    $a1
    local   $t0,.Lphase_gate
    jr      $t0
     nop

    .org rre_image + RRE_BODY-40
.Lopen:
    /* VR4300 §6.3.3 and §4.6.5, Figure 4-17. The triplets recover
       CPU clocks, including the resident one-clock load interlock. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    nop
rre_body:
    .rept RRE_SLOTS
    nop
    .endr
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,RRE_STAMP($a0)
    sw      $t1,RRE_STAMP+4($a0)
    sw      $t2,RRE_STAMP+8($a0)
    sw      $t3,RRE_STAMP+12($a0)
    sw      $t4,RRE_STAMP+16($a0)
    sw      $t5,RRE_STAMP+20($a0)
    sw      $v0,RRE_VALUES($a0)
    sw      $v1,RRE_VALUES+4($a0)
    sw      $t6,RRE_USED($a0)
    sw      $t7,RRE_USED+4($a0)
    tags    RRE_IPOST,RRE_DPOST
    lw      $t8,RRE_SAVED($a0)
    lw      $t9,RRE_SAVED+4($a0)
    mtc0    $t8,$28
    mtc0    $t9,$29
    nop
    jr      $ra
     nop
    .balign 32
.Lbody_end:

/* Keep three consecutive raw RI samples in registers. Prefer the triple
   with a same-state pair immediately before the new state. */
rre_poll:
    warm    rre_poll,.Lpoll_end
    lui     $t9,0xa470
    lui     $a2,1
    ori     $a3,$zero,4096
    move    $v0,$zero
    mfc0    $t0,$9
    lw      $t1,16($t9)
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,16($t9)
    mfc0    $t5,$9
    b       .Lpoll_start
     nop
    .balign 32
.Lpoll_start:
    mfc0    $t6,$9
rre_poll_lw:
    lw      $t7,16($t9)
    and     $t8,$t7,$a2
    mfc0    $v1,$9
    xor     $t8,$t7,$t4
    and     $t8,$t8,$a2
    bnez    $t8,.Lchanged
     addiu  $a3,$a3,-1
.Ladvance:
    move    $t0,$t3
    move    $t1,$t4
    move    $t2,$t5
    move    $t3,$t6
    move    $t4,$t7
    bnez    $a3,.Lpoll_start
     move   $t5,$v1
    b       .Lsave
     nop
.Lchanged:
    xor     $t8,$t1,$t4
    and     $t8,$t8,$a2
    bnez    $t8,.Ladvance
     nop
    ori     $v0,$zero,1
.Lsave:
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $t6,24($a0)
    sw      $t7,28($a0)
    sw      $v1,32($a0)
    sw      $v0,RRE_EDGE_CAT($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    local   $t2,rre_poll_lw
    cache   0x04,0($t2)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,RRE_EDGE_TAG($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    jr      $ra
     nop
    .balign 32
.Lpoll_end:

rre_shot:
    warm    rre_shot,.Lshot_end
    lw      $t9,RRE_SHOT_PORT($a0)
    lw      $a1,RRE_SHOT_GATE($a0)
    li      $t0,RRE_DATA
    lw      $t1,0($t0)
    b       .Lshot_start
     nop
    .balign 32
.Lshot_start:
    gate    $a1
    mfc0    $t3,$9
rre_shot_lw:
    lw      $t4,0($t9)
    mfc0    $t5,$9
    addiu   $a1,$a1,RRE_SHOT_DELAY
    lui     $t9,0xa470
    gate    $a1
    mfc0    $t6,$9
    lw      $t7,16($t9)
    mfc0    $t8,$9
    sw      $t3,RRE_SHOT_TEST($a0)
    sw      $t4,RRE_SHOT_TEST+4($a0)
    sw      $t5,RRE_SHOT_TEST+8($a0)
    sw      $t6,RRE_SHOT_CONFIRM($a0)
    sw      $t7,RRE_SHOT_CONFIRM+4($a0)
    sw      $t8,RRE_SHOT_CONFIRM+8($a0)
    jr      $ra
     nop
    .balign 32
.Lshot_end:

/* a3 selects both the Count half and RCP residue. Preserve the two
   staged addresses until the branch to the unchanged timed body. */
.Lphase_gate:
    local   $t9,.Lphase_runway+20
    accu_count_phase_jump $v0
.Lphase_runway:
    .rept 5
    nop
    .endr
    b       .Lopen
     move   $a3,$v1
    .balign 32
.Lanchor_validate:
    /* Require a 17-Count issue interval and 12-15 Count of service.
       The fast class closes one Count later at the second real stamp
       so both service classes use the existing 30-32 Count aperture. */
    subu    $t0,$t6,$v0
    xori    $t0,$t0,17
    sltiu   $t0,$t0,1
    and     $v1,$v1,$t0
    subu    $t0,$t7,$t6
    addiu   $t0,$t0,-12
    sltiu   $t1,$t0,4
    and     $v1,$v1,$t1
    bnez    $t0,.Lanchor_saved
     nop
    move    $t7,$t8
.Lanchor_saved:
    local   $t0,.Lanchor_return
    jr      $t0
     nop
    .balign 32
rre_end:
    /* Appended only by the tapped scope. t0 and v0 already hold the
       preceding low service interval and issue stamp. Preserve the
       evidence before applying the original validation and normalization. */
    .globl rre_tap_end,rre_tap_warm,rre_tap_mask,rre_tap_high,rre_tap_pad,rre_tap_seen,rre_tap_redirect
    sw      $v0,RAH_LOW_OPEN($a0)
    sw      $t1,RAH_LOW_LATER($a0)
    addu    $t1,$v0,$t0
    sw      $t1,RAH_LOW_RETURN($a0)
    sw      $v1,RAH_LOW_WORD($a0)
    sw      $t6,RAH_HIGH_OPEN($a0)
    sw      $t7,RAH_HIGH_RETURN($a0)
    sw      $t8,RAH_HIGH_LATER($a0)
    sw      $t4,RAH_HIGH_WORD($a0)
    sltu    $v1,$zero,$v1
    local   $k0,.Lanchor_validate
    jr      $k0
     nop
    .balign 32
rre_tap_end:
rre_tap_warm:
    local   $t1,rre_tap_end
rre_tap_mask:
    and     $a3,$t4,$t3
rre_tap_high:
    bnez    $a3,1f
     nop
1:
rre_tap_pad:
    move    $t1,$t8
rre_tap_seen:
    move    $v1,$t4
rre_tap_redirect:
    local   $k0,rre_end
    jr      $k0
     nop
    .set pop
