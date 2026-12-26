#include "vi_reenable_conflict_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.vi_reenable_conflict,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl vrc_image,vrc_end,vrc_first_store,vrc_reload,vrc_drain
    .globl vrc_before_prime,vrc_reuse_pre,vrc_after_reload,vrc_reuse_entry
    .globl vrc_successor,vrc_successor_read,vrc_reuse_drain
    .globl vrc_header_tail
    .globl vrc_warm_limit,vrc_prime,vrc_after_header,vrc_record,vrc_record_demand,vrc_tags
    .globl vrc_header_pre,vrc_header_prime,vrc_header_post,vrc_header_post_return
    .globl vrc_header_load,vrc_header_end
vrc_image:
    move    $t0,$sp
    addiu   $sp,$a0,VRC_FRAME
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,56($sp)
    sw      $t1,60($sp)
    sw      $zero,64($sp)
    move    $s0,$a0
    addiu   $s1,$s0,VRC_VICTIM
    lw      $s2,VRC_DEST($s0)
    lw      $s3,VRC_ORIGIN($s0)
    lw      $s4,VRC_STOP($s0)
    lw      $s5,VRC_SEED($s0)
    lw      $a3,VRC_PHASE($s0)
    lw      $v1,VRC_DIRTY($s0)
    addiu   $t9,$a1,.Lgate_end-vrc_image
vrc_warm_limit:
    addiu   $t1,$a1,vrc_end-vrc_image
    move    $t0,$a1
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    /* Warm the old logger's two destination lines before the
       fixture's parameter and offer lines take their places. */
    lw      $t0,0($s2)
    lw      $t0,8($s2)
    lw      $t0,0($s1)
    lw      $t0,20($s1)
    beqz    $v1,2f
     nop
    sw      $s5,0($s1)
    sw      $s5,20($s1)
2:  sync

    .macro tag index,base,out
    cache   0x05,\index(\base)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\out($s0)
    .endm

    .macro tags offset
    tag 0,$s1,\offset
    tag 16,$s1,\offset+4
    tag 0,$s2,\offset+8
    tag 8,$s2,\offset+12
    .endm

    tags VRC_PRE
    /* Make the victim page and then the output page the last two
       demand reads. KSEG1 keeps the prepared D-cache tags intact. */
vrc_before_prime:
    lui     $t0,0x2000
    or      $t1,$s1,$t0
.Lvrc_prime:
vrc_prime:
    or      $t0,$s2,$t0
    lw      $t1,12($t1)
    or      $t1,$t1,$zero
    lw      $t0,20($t0)
    or      $t0,$t0,$zero
    accu_count_phase_jump $s3
    .rept 5
    nop
    .endr
.Lgate_end:
    b       .Lopen
     nop

    .macro pair a,b
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    .endm

.Lopen:
    pair $a0,$a1
    .rept 4
    nop
    .endr
    mfc0    $t8,$9
vrc_first_store:
    /* VRE1 logs disable_close to row +8, saves it on the frame,
       then writes the other three header words. */
    sw      $s5,8($s2)
    sw      $s5,64($sp)
vrc_header_tail:
    sw      $s5,0($s2)
    sw      $s5,4($s2)
    sw      $s5,12($s2)
    pair $a2,$a3
    addiu   $v1,$zero,1
vrc_after_header:
    beq     $s4,$v1,.Lrecord
     move   $v0,$zero
vrc_reload:
    /* First iteration of the old live->offer word copy. */
    lw      $v0,20($s1)
    addiu   $v1,$s1,24
    or      $v0,$v0,$zero
    pair $t0,$t1
    addiu   $v1,$zero,2
vrc_after_reload:
    beq     $s4,$v1,.Lrecord
     nop
    sw      $v0,16($s2)
    pair $t2,$t3
vrc_drain:
    sync
    pair $t4,$t5
    lui     $v1,0xa440
    lw      $v1,16($v1)
    or      $v1,$v1,$zero
    pair $t6,$t7

.Lrecord:
vrc_record:
    sw      $a0,VRC_OPEN($s0)
    sw      $a1,VRC_OPEN+4($s0)
    sw      $t8,VRC_OPEN+8($s0)
    sw      $a2,VRC_CUTS($s0)
    sw      $a3,VRC_CUTS+4($s0)
    sw      $v0,VRC_WORD($s0)
    sw      $v1,VRC_CURRENT($s0)
    addiu   $v1,$zero,1
    beq     $s4,$v1,.Ltags
     nop
    sw      $t0,VRC_CUTS+8($s0)
    sw      $t1,VRC_CUTS+12($s0)
vrc_record_demand:
    bnez    $s4,.Ltags
     nop
    sw      $t2,VRC_CUTS+16($s0)
    sw      $t3,VRC_CUTS+20($s0)
    sw      $t4,VRC_CUTS+24($s0)
    sw      $t5,VRC_CUTS+28($s0)
    sw      $t6,VRC_CUTS+32($s0)
    sw      $t7,VRC_CUTS+36($s0)
.Ltags:
vrc_tags:
    sync
    tags VRC_POST
    /* Inspect backing memory before any report stores or C stack
       accesses can themselves evict one of the surviving live lines. */
    lui     $t0,0x2000
    or      $t1,$s1,$t0
    lw      $t2,0($t1)
    lw      $t3,20($t1)
    sw      $t2,VRC_BACKING($s0)
    sw      $t3,VRC_BACKING+4($s0)
    lw      $t0,56($sp)
    lw      $t1,60($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    jr      $ra
     move   $sp,$t0
    .balign 32

vrc_reuse_entry:
    lw      $k0,VRC_NEXT($a0)
    b       vrc_image
     move   $k1,$zero

vrc_reuse_pre:
    /* a2 selects the successor before the opening stamps reuse it.
       For the clean-displaced control, reacquire both output tags
       without writing them. Preserve the frame store in every arm. */
    andi    $t2,$a2,VRC_CLEAN_DISPLACED
    beqz    $t2,1f
     andi   $a2,$a2,15
    lw      $t0,0($s2)
    lw      $t0,8($s2)
    or      $t0,$t0,$zero
    tags VRC_PRE
1:
    /* Touch the independent index before the original KSEG1 primers. */
    beqz    $a2,1f
     addiu  $t1,$zero,VRC_RESIDENT
    lw      $t0,0($k0)
    or      $t0,$t0,$zero
    beq     $a2,$t1,1f
     nop
    cache   0x11,0($k0)
    sync
1:  cache   0x05,0($k0)
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,VRC_NEXT_PRE($s0)
    lui     $t0,0x2000
    b       .Lvrc_prime
     or     $t1,$s1,$t0

    /* Patch the original post-reload branch to enter this span.
       Its existing delay slot and the prefix PCs are unchanged. */
    .balign 32
    .rept VRC_RUNWAY
    or      $zero,$zero,$zero
    .endr
vrc_successor:
    sw      $v0,0($k0)
    or      $k1,$k1,$zero
    pair $t2,$t3
vrc_reuse_drain:
    sync
    pair $t4,$t5
    lui     $v1,0xa440
    lw      $v1,16($v1)
    or      $v1,$v1,$zero
    pair $t6,$t7

    sw      $k1,VRC_NEXT_VALUE($s0)
    cache   0x05,0($k0)
    nop
    nop
    mfc0    $t9,$28
    sw      $t9,VRC_NEXT_POST($s0)
    lui     $t9,0x2000
    or      $t9,$k0,$t9
    lw      $k1,0($t9)
    sw      $k1,VRC_NEXT_BACKING($s0)
    b       .Lrecord
     nop

vrc_successor_read:
    lw      $k1,0($k0)
    .balign 32
vrc_end:

    /* The header sweep copies only the compact worker and these helpers.
       Mixed arms prepare one dirty word before either page primer. t9
       still holds the phase-gate target and a3 the requested residue. */
vrc_header_pre:
    lw      $t1,VRC_HEADER_MASK($s0)
    addiu   $t2,$zero,1
    bne     $t1,$t2,1f
     addiu  $t2,$zero,2
    sw      $s5,0($s1)
1:  bne     $t1,$t2,2f
     lw     $t1,VRC_HEADER_KIND($s0)
    sw      $s5,20($s1)
2:  beqz    $t1,4f
     lw     $k0,VRC_NEXT($s0)
    lw      $t0,0($k0)
    or      $t0,$t0,$zero
    addiu   $t2,$zero,VRC_HEADER_RESIDENT
    beq     $t1,$t2,3f
     nop
    cache   0x11,0($k0)
3:  tag 0,$k0,VRC_NEXT_PRE
4:  sync
    lui     $t0,0x2000
vrc_header_prime:
    b       .
     or     $t1,$s1,$t0

vrc_header_post:
    sync
    tag 0,$k0,VRC_NEXT_POST
    lui     $t0,0x2000
    or      $t0,$k0,$t0
    lw      $t2,0($t0)
    sw      $t2,VRC_NEXT_BACKING($s0)
vrc_header_post_return:
    b       .
     nop

vrc_header_load:
    lw      $v0,0($k0)
    .balign 32
vrc_header_end:
    .set pop
