#include "visible_dirty_read_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .section .rodata.visible_dirty_read,"a",@progbits
    .balign 32
    .globl vdr_image,vdr_end,vdr_pad,vdr_close,vdr_load,vdr_peer
vdr_image:
    b       .Lprepare
     nop

    .balign 32
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
vdr_load:
    lw      $a2,0($s1)
    or      $a2,$a2,$zero
    jr      $s3
     nop

vdr_pad:
    .rept VDR_PAD_CLOCKS
    nop
    .endr
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
vdr_peer:
    lw      $v0,0($s2)
    or      $v0,$v0,$zero
vdr_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    /* Observe the refill's tags before the untimed reads that verify all
       16 demand bytes. Scratch stores cannot evict either tested index. */
    sync
    cache   0x05,0($s1)
    nop
    nop
    nop
    mfc0    $t9,$28
    sw      $t9,VDR_POST_TAG($s0)
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t9,$28
    sw      $t9,VDR_PEER_POST_TAG($s0)
    lw      $t9,4($s1)
    sw      $t9,VDR_DEMAND_TAIL($s0)
    lw      $t9,8($s1)
    sw      $t9,VDR_DEMAND_TAIL+4($s0)
    lw      $t9,12($s1)
    sw      $t9,VDR_DEMAND_TAIL+8($s0)
    sw      $a1,VDR_PRIME_OPEN($s0)
    sw      $a0,VDR_PRIME_CLOSE($s0)
    lui     $t9,0xa440
    lw      $t9,16($t9)
    sw      $t0,VDR_OPEN($s0)
    sw      $t1,VDR_OPEN+4($s0)
    sw      $t2,VDR_OPEN+8($s0)
    sw      $t3,VDR_PEER_OPEN($s0)
    sw      $t4,VDR_PEER_OPEN+4($s0)
    sw      $t5,VDR_PEER_OPEN+8($s0)
    sw      $t6,VDR_CLOSE($s0)
    sw      $t7,VDR_CLOSE+4($s0)
    sw      $t8,VDR_CLOSE+8($s0)
    sw      $a2,VDR_WORD($s0)
    sw      $v0,VDR_PEER_WORD($s0)
    sw      $v1,VDR_PRIME_WORD($s0)
    sw      $s6,VDR_EDGE_LO($s0)
    sw      $s7,VDR_EDGE_HI($s0)
    sw      $fp,VDR_BEAM($s0)
    sw      $t9,VDR_BEAM_AFTER($s0)
    lui     $t9,0xa470
    lw      $t9,16($t9)
    sw      $t9,VDR_REFRESH_AFTER($s0)
    b       .Lreturn
     ori    $v0,$zero,1

.Lprepare:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)

    move    $s0,$a0
    li      $s1,VDR_DEMAND
    lw      $s2,VDR_PLAN_PEER($a1)
    lw      $s3,VDR_PLAN_JUMP($a1)
    lw      $s4,VDR_PLAN_ORIGIN($a1)
    lw      $s5,VDR_PLAN_AGE($a1)
    lw      $t2,VDR_PLAN_RESIDENT($a1)
    lw      $t3,VDR_PLAN_DIRTY($a1)
    li      $t0,VDR_VICTIM
    li      $t1,VDR_WORD_DIRTY
    cache   0x01,0($s2)
    beqz    $t2,1f
     nop
    lw      $t2,0($s2)
1:  lw      $t2,0($t0)
    beqz    $t3,2f
     nop
    sw      $t1,0($t0)
2:  sync
    cache   0x05,0($s1)
    nop
    nop
    nop
    mfc0    $t2,$28
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t3,$28
    sw      $t2,VDR_PRE_TAG($s0)
    sw      $t3,VDR_PEER_PRE_TAG($s0)

    /* The image fits in one I-cache footprint. All plan and stack
       reads above precede warming; the poll and both cuts stay here. */
    li      $t0,VDR_CODE
    addiu   $t1,$t0,vdr_end-vdr_image
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,3b
     nop

    lui     $a0,0xa440
    mfc0    $t0,$9
    li      $a1,2000000
    addu    $a1,$a1,$t0
    mfc0    $t1,$13
    andi    $t2,$t1,0x400
    bnez    $t2,.Lfailed
     sw     $t1,VDR_CLEAR_CAUSE($s0)

    /* Latch a fresh VI compare via IP2. Use Count samples around the
       last low and first high Cause reads, without any MMIO polling. */
4:  mfc0    $s6,$9
5:  mfc0    $t1,$13
    mfc0    $s7,$9
    andi    $t2,$t1,0x400
    bnez    $t2,6f
     subu   $t2,$s7,$a1
    bltz    $t2,5b
     move   $s6,$s7
    b       .Lfailed
     nop
6:  lw      $fp,16($a0)
    sw      $t1,VDR_RISE_CAUSE($s0)
    addu    $s5,$s5,$s7
    addiu   $t0,$s5,-135
7:  mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,7b
     nop
    lui     $t2,0xa470
    lw      $t2,16($t2)
    sw      $t2,VDR_REFRESH_BEFORE($s0)
    sync
    addiu   $t0,$s5,-100
9:  mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,9b
     nop

    /* Last deliberate RDRAM access: one uncached read of the demand
       page. The tag of the demand index still belongs to the victim.
       Keep the refill and following offer independent of the timing
       observer (VR4300 manual §§4.6.5, 4.9, 11.3.2). */
    li      $t2,VDR_PRIMER
    mfc0    $a1,$9
    lw      $v1,0($t2)
    or      $v1,$v1,$zero
    mfc0    $a0,$9
    addiu   $t0,$s5,-33
8:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,8b
     nop
    li      $t9,VDR_CODE
    addiu   $t9,$t9,.Lrunway-vdr_image+20
    accu_count_phase_jump $s4

.Lfailed:
    move    $v0,$zero
.Lreturn:
    /* Invalidate a possibly dirty fixture line on a failed gate too. */
    li      $t2,VDR_DEMAND
    mtc0    $zero,$28
    mtc0    $zero,$29
    cache   0x09,0($t2)
    lw      $t0,72($sp)
    lw      $t1,76($sp)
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
    ld      $fp,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

    .balign 32
vdr_end:
