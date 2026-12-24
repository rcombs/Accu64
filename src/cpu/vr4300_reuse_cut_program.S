#include "vr4300_reuse.h"
#include "vr4300_reuse_loop.inc"
#include "rdram_fixtures.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

#define CUT_CODE (ACCU_SCRATCH_BASE + REUSE_CUT_CODE_OFFSET)

    .set push
    .set noreorder
    .set noat
    .section .rodata.reuse_cut_program,"a",@progbits
    .balign 32

    /* Keep the loop within the same offsets of its instruction lines as
       RUD1. The optional landing copy sits earlier in the warm image. A
       real taken branch and its original D load feed the repeat cut. */
    .macro cut_worker name,dirty
    .balign 32
    .globl \name,\name\()_end,\name\()_sites
\name:
    daddiu  $sp,$sp,-32
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,16($sp)
    sw      $t1,20($sp)
    move    $s0,$a0
    lw      $s1,REUSE_CUT_B($a1)
    lw      $t5,REUSE_SHORT_ORIGIN($a1)
    li      $t0,-64
    and     $t0,$t0,$a0
    cache   0x01,0($t0)
    cache   0x01,16($t0)
    cache   0x01,32($t0)
    sync
    li      $t0,CUT_CODE
    lui     $t1,%hi(CUT_CODE + (\name\()_end - \name))
    addiu   $t1,$t1,%lo(CUT_CODE + (\name\()_end - \name))
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,.Lwarm\@
     nop
    b       .Lgate\@
     nop

    .balign 32
    .space  20,0
.Lfinish\@:
    b       .Lcut\@
     nop

    .balign 32
    .space  20,0
    reuse_loop .Lrepeat\@,.Lrepeat\@,\dirty
    sync
    mfc0    $t4,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9
    b       .Lrecord\@
     nop

    .balign 32
.Lgate\@:
    sru_refresh_poll
    bnez    $v1,.Lready\@
     move   $t9,$t7
    b       .Lreturn\@
     nop
.Lready\@:
    lui     $t8,0xa470
    lw      $t8,16($t8)
    sw      $t8,REUSE_DISTANCE_RI_BEFORE($a1)
    sync
    lui     $t8,0x2000
    or      $t8,$t8,$a0
    lw      $t8,0($t8)
.Lwait\@:
    mfc0    $t8,$9
    subu    $t8,$t8,$t9
    sltiu   $t8,$t8,192
    bnez    $t8,.Lwait\@
     nop
    move    $t0,$a2
    move    $v1,$t9
    lui     $t9,%hi(CUT_CODE + (.Lpad\@ - \name) + 20)
    addiu   $t9,$t9,%lo(CUT_CODE + (.Lpad\@ - \name) + 20)
    accu_count_phase_jump $t5
    .balign 32
    .space  8,0
.Lpad\@:
    .space  20,0
    b       .Lopen\@
     nop
.Lopen\@:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    nop
    reuse_loop .Lfirst\@,.Lfirst\@,\dirty
    sync
.Lcut\@:
    /* Every cut redirects with a taken branch and a NOP. Start the
       three/three-clock closing triplet before any data observation. */
    mfc0    $t4,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9
.Lrecord\@:
    lui     $t0,0xa470
    lw      $t0,16($t0)
    mfc0    $t7,$9
    lui     $t6,0x2000
    or      $t8,$s0,$t6
    or      $t6,$s1,$t6
    lw      $t8,8($t8)
    lw      $t6,8($t6)

    sw      $t0,REUSE_SHORT_RI($a1)
    sw      $t7,REUSE_DISTANCE_RI_END($a1)
    sw      $k0,REUSE_SHORT_COUNTS($a1)
    sw      $k1,REUSE_SHORT_COUNTS+4($a1)
    sw      $t5,REUSE_SHORT_COUNTS+8($a1)
    sw      $t4,REUSE_SHORT_COUNTS+12($a1)
    sw      $a2,REUSE_SHORT_COUNTS+16($a1)
    sw      $a3,REUSE_SHORT_COUNTS+20($a1)
    subu    $t4,$t4,$t5
    sw      $t4,0($a1)
    sw      $a0,4($a1)
    sw      $t1,8($a1)
    sw      $t2,12($a1)
    sw      $t3,16($a1)
    sw      $t8,20($a1)
    sw      $t6,24($a1)
    sw      $v0,36($a1)
    sw      $v1,40($a1)
    sw      $t5,44($a1)

    li      $t0,-64
    and     $t0,$t0,$s0
    .irp    i,0,1,2
    cache   0x05,16*\i($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,REUSE_CUT_TAGS+4*\i($a1)
    .endr
.Lreturn\@:
    lw      $t0,16($sp)
    lw      $t1,20($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     daddiu $sp,$sp,32
    .balign 32
\name\()_end:
\name\()_sites:
    .word   .Lfirst\@ - \name, .Lfirst\@_after_a - \name, .Lfirst\@_after_c - \name, .Lfirst\@_after_b - \name
    .word   .Lrepeat\@ - \name, .Lrepeat\@_after_a - \name, .Lrepeat\@_after_c - \name, .Lrepeat\@_after_b - \name
    .word   .Lfinish\@ - \name, .Lfirst\@_branch - \name, .Lrepeat\@_branch - \name, .Lcut\@ - \name
    .endm

    cut_worker ruc_clean,0
    cut_worker ruc_dirty,1
    .set pop
