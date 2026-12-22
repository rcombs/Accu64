#include "cross_dirty_store_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cross_dirty_store_image,"a",@progbits
    .balign 32
    .globl xds_image, xds_end, xds_store, xds_walk, xds_redirty, xds_close, xds_finish
    .globl xds_expect, xds_verify

    .macro xds_tags offset
    cache   0x05,0($s1)
    nop
    mfc0    $t6,$28
    cache   0x05,0($s3)
    nop
    mfc0    $t7,$28
    sw      $t6,\offset($s0)
    sw      $t7,\offset+4($s0)
    .endm

xds_image:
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
    li      $s1,XDS_A
    lw      $s2,XDS_B($s0)
    li      $s3,XDS_HIT
    lw      $s5,XDS_DIRTY($s0)
    lw      $s6,XDS_ITER($s0)
    lw      $s7,XDS_ORIGIN($s0)
    lw      $a3,XDS_PHASE($s0)
    mfc0    $t3,$28
    mfc0    $t4,$29
    sw      $t3,XDS_TAGLO_SAVE($s0)
    sw      $t4,XDS_TAGHI_SAVE($s0)

    li      $t0,XDS_CODE
    addiu   $t1,$t0,xds_end-xds_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    move    $t0,$s0
    addiu   $t1,$s0,(XDS_BYTES+15)&-16
.Lwarm_data:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_data
     nop
    lw      $t0,0($s3)

    /* Take the next adjacent VI edge after warming. The timed
       horizontal age stays fixed even when setup crosses a field. */
    lui     $t0,0xa440
    mfc0    $t3,$9
    lw      $t2,16($t0)
    andi    $t2,$t2,0x3fe
    li      $t4,XDS_EDGE_LIMIT
    addu    $t4,$t4,$t3
.Ledge:
    mfc0    $t7,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    andi    $t5,$t5,0x3fe
    subu    $t8,$t6,$t4
    bgez    $t8,.Ltimeout
     addiu  $t1,$t2,2
    beq     $t5,$t1,.Lfound
     nop
    move    $t2,$t5
    b       .Ledge
     move   $t3,$t7
.Ltimeout:
    b       .Lleave
     ori    $v0,$zero,1
.Lfound:
    sw      $t5,XDS_LINE($s0)
    sw      $t3,XDS_EDGE($s0)
    sw      $t6,XDS_EDGE+4($s0)
    sw      $t2,XDS_BEAM($s0)
    sw      $t5,XDS_BEAM+4($s0)
    addiu   $t6,$t6,XDS_EDGE_AGE
.Lage:
    mfc0    $t4,$9
    subu    $t4,$t4,$t6
    bltz    $t4,.Lage
     nop

    /* VR4300 User's Manual §4.9 and §11.7. The two visits to the
       conflicting index leave B resident. Dirtying B here is a hit.
       The measured SW below misses and allocates the other line. */
    lw      $t3,0($s1)
    lw      $t4,0($s2)
    sw      $t3,XDS_SEED($s0)
    sw      $t4,XDS_SEED+4($s0)
    move    $s4,$t4
    beqz    $s5,.Lseeded
     nop
    li      $s4,XDS_B_MARK
    sw      $s4,0($s2)
.Lseeded:
    xds_tags XDS_PRETAG

    li      $t0,XDS_WALK0
    li      $t1,XDS_WALK1
    ori     $a0,$zero,XDS_SENTINEL
    ori     $a2,$zero,XDS_SENTINEL
    mfc0    $t6,$9
xds_walk:
    nop                         /* Two independent cold walkers or sham. */
    nop
    mfc0    $t7,$9
    sw      $t6,XDS_WALK_COUNT($s0)
    sw      $t7,XDS_WALK_COUNT+4($s0)
    sw      $a0,XDS_WALK_VALUE($s0)
    sw      $a2,XDS_WALK_VALUE+4($s0)
    move    $t0,$zero
xds_expect:
    li      $t1,XDS_HIT_WORD
    li      $t2,XDS_A_MARK
    ori     $v0,$zero,XDS_SENTINEL
    ori     $v1,$zero,XDS_SENTINEL
    li      $t9,XDS_CODE
    addiu   $t9,$t9,.Lrunway-xds_image+20
    accu_count_phase_jump $s7
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org xds_image+XDS_SW_OFFSET-36
.Lopen:
    /* VR4300 User's Manual §6.3.3. Exact CPU brackets use
       3/5-clock opening and 3/3-clock closing Count triplets. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
xds_store:
    sw      $t2,0($s1)
    /* Move the adjacent LW B and resident LW together. The train
       keeps its redirty slot and total static length for all gaps. */
    .rept (XDS_RUNWAY_SLOTS-1)
    nop
    .endr
    xor     $t9,$v0,$s4
    or      $t0,$t0,$t9
xds_verify:
    xor     $t9,$v1,$t1
    or      $t0,$t0,$t9
    xor     $s4,$s4,$s5
xds_redirty:
    nop                         /* SW s4,0(s2) in the dirty train. */
    xori    $t2,$t2,1
    .rept XDS_DWELL_SLOTS
    nop
    .endr
    addiu   $s6,$s6,-1
    bnez    $s6,xds_store
     nop
xds_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
xds_finish:
    sw      $t3,XDS_STAMPS($s0)
    sw      $t4,XDS_STAMPS+4($s0)
    sw      $t5,XDS_STAMPS+8($s0)
    sw      $t6,XDS_STAMPS+12($s0)
    sw      $t7,XDS_STAMPS+16($s0)
    sw      $t8,XDS_STAMPS+20($s0)
    sw      $v0,XDS_READ($s0)
    sw      $v1,XDS_READ+4($s0)
    sw      $t0,XDS_ERRORS($s0)
    sync
    mfc0    $t3,$9
    sw      $t3,XDS_ORDER($s0)
    xds_tags XDS_POSTTAG
    /* Witness both backing lines before returning to a caller that
       can take the same D-cache index. Flush after the uncached cut. */
    lui     $t4,0x2000
    or      $t5,$s1,$t4
    or      $t6,$s2,$t4
    or      $t7,$s3,$t4
    lw      $v0,0($t5)
    lw      $v1,0($t6)
    lw      $t4,4($t7)
    sw      $v0,XDS_BACKING($s0)
    sw      $v1,XDS_BACKING+4($s0)
    sw      $t4,XDS_BACKING+8($s0)
    cache   0x15,0($s1)
    cache   0x15,0($s2)
    cache   0x15,0($s3)
    sync
    move    $v0,$zero
.Lleave:
    lw      $t3,XDS_TAGLO_SAVE($s0)
    lw      $t4,XDS_TAGHI_SAVE($s0)
    mtc0    $t3,$28
    mtc0    $t4,$29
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
    .balign 32,0
xds_end:
    .set pop
