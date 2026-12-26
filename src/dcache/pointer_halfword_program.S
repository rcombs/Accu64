#include "pointer_halfword_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata.pointer_halfword_image,"a",@progbits
    .balign 32
    .globl pha_image,pha_open,pha_store,pha_follow,pha_end

    .macro pha_triplet a,b,c
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    nop
    nop
    mfc0    \c,$9
    .endm

/* a0 is the uncached trace. All Count taps and walk state stay
   in registers from the first pointer LW through the drain. */
pha_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,PHA_TAG_SAVE($s0)
    sw      $t1,PHA_TAG_SAVE+4($s0)
    li      $t0,PHA_CODE
    addiu   $t1,$t0,pha_end-pha_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    li      $s1,PHA_NODES
    lw      $s2,PHA_LENGTH($s0)
    li      $s3,PHA_STORE_WORD
    lw      $s4,PHA_ORIGIN($s0)
    lw      $s7,PHA_VICTIM($s0)
    lw      $t5,PHA_DIRTY($s0)
    lw      $t6,PHA_HOT($s0)
    li      $t0,PHA_DEMAND
    move    $t1,$s7
    move    $t2,$s1
    li      $t7,PHA_DIRTY_WORD
    li      $t4,PHA_LINES
.Lprepare:
    beqz    $t6,.Lvictim
     nop
    lw      $t3,0($t2)
    b       .Ltag
     lw     $t3,0($t0)
.Lvictim:
    /* A recently copied instruction image can have a different
       physical tag at a node index. Write back and invalidate the
       index, including any unrelated dirty line, before the offer. */
    cache   0x01,0($t2)
    lw      $t3,0($t1)
    beqz    $t5,.Ltag
     nop
    sw      $t7,0($t1)
.Ltag:
    cache   0x05,0($t2)
    nop
    mfc0    $t8,$28
    cache   0x05,0($t0)
    nop
    mfc0    $t9,$28
    subu    $t3,$t2,$s1
    srl     $t3,$t3,2
    addu    $t3,$t3,$s0
    sw      $t8,PHA_NODE_PRE($t3)
    sw      $t9,PHA_INDEX_PRE($t3)
    addiu   $t0,$t0,16
    addiu   $t1,$t1,16
    addiu   $t4,$t4,-1
    bnez    $t4,.Lprepare
     addiu  $t2,$t2,16
    sync

    /* Bracket a transition into the requested RI BANK polarity.
       Leave idle cycles between reads so refresh can proceed. */
    lui     $t0,0xa470
    lw      $t8,PHA_BANK($s0)
    lw      $a3,PHA_PHASE($s0)
    mfc0    $t4,$9
    lw      $t2,16($t0)
    move    $t3,$t4
.Ledge:
    .rept 32
    nop
    .endr
    mfc0    $t7,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    subu    $t1,$t6,$t4
    sltiu   $t1,$t1,16384
    beqz    $t1,.Ltimeout
     xor    $t1,$t5,$t2
    srl     $t1,$t1,16
    andi    $t1,$t1,1
    beqz    $t1,.Lretry
     srl    $t1,$t5,16
    andi    $t1,$t1,1
    beq     $t1,$t8,.Ledge_found
     nop
.Lretry:
    move    $t2,$t5
    b       .Ledge
     move   $t3,$t7
.Ltimeout:
    b       .Lreturn
     li     $v0,1
.Ledge_found:
    sw      $t3,PHA_EDGE($s0)
    sw      $t6,PHA_EDGE+4($s0)
    sw      $t5,PHA_RI($s0)
    addiu   $t6,$t6,PHA_EDGE_AGE
.Lwait:
    mfc0    $t1,$9
    subu    $t1,$t1,$t6
    bltz    $t1,.Lwait
     nop

    /* Prime both physical pages using disjoint uncached words.
       No further data-bus transaction precedes the pointer LW. */
    li      $t0,PHA_DEMAND_PRIME | 0x20000000
    lui     $t1,0x2000
    or      $t1,$s7,$t1
    lw      $s5,0($t0)
    lw      $s6,PHA_VICTIM_PRIME($t1)
    li      $a1,PHA_STORE_PLUS2
    li      $a0,PHA_STORE_PLUS4
    li      $t9,PHA_CODE
    addiu   $t9,$t9,.Lrunway-pha_image+20
    accu_count_phase_jump $s4
.Lrunway:
    .rept 5
    nop
    .endr
    /* The common jump is calibrated for a 3/5-clock opening
       triplet. Add two clocks for this 3/3-clock triplet. */
    nop
    nop
    b       pha_open
     nop

    .org pha_image+PHA_OPEN_OFFSET
pha_open:
    /* VR4300 UM §§4.6.5–7, 6.3.3 and 11.3.2. One spacer before
       using a loaded pointer. Only memory opcodes change across
       the store controls. CACHE maintenance and publishing follow
       all three Count brackets. */
    pha_triplet $t3,$t4,$t5
.Lnode:
    lw      $a2,8($s1)
    nop
pha_store:
    sh      $s3,0($a2)
    sh      $a1,2($a2)
    sh      $a0,4($a2)
pha_follow:
    lw      $s1,0($s1)
    nop
    addiu   $s2,$s2,-1
    bnez    $s2,.Lnode
     nop
    or      $s1,$s1,$zero        /* Include use of the final LW. */
    pha_triplet $t6,$t7,$t8
    sync
    pha_triplet $v0,$v1,$t9

    sw      $t3,PHA_OPEN($s0)
    sw      $t4,PHA_OPEN+4($s0)
    sw      $t5,PHA_OPEN+8($s0)
    sw      $t6,PHA_CLOSE($s0)
    sw      $t7,PHA_CLOSE+4($s0)
    sw      $t8,PHA_CLOSE+8($s0)
    sw      $v0,PHA_DRAIN($s0)
    sw      $v1,PHA_DRAIN+4($s0)
    sw      $t9,PHA_DRAIN+8($s0)
    sw      $s5,PHA_PRIME($s0)
    sw      $s6,PHA_PRIME+4($s0)
    sw      $s1,PHA_VALUE($s0)
    sw      $a2,PHA_TARGET($s0)

    /* Record the settled tags before returning through the C stack. */
    li      $t0,PHA_NODES
    li      $t1,PHA_DEMAND
    move    $t2,$s0
    li      $t3,PHA_LINES
.Lfinal_tags:
    cache   0x05,0($t0)
    nop
    mfc0    $t4,$28
    cache   0x05,0($t1)
    nop
    mfc0    $t5,$28
    sw      $t4,PHA_NODE_POST($t2)
    sw      $t5,PHA_INDEX_POST($t2)
    addiu   $t0,$t0,16
    addiu   $t1,$t1,16
    addiu   $t3,$t3,-1
    bnez    $t3,.Lfinal_tags
     addiu  $t2,$t2,4
    move    $v0,$zero
.Lreturn:
    lw      $t0,PHA_TAG_SAVE($s0)
    lw      $t1,PHA_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
pha_end:
