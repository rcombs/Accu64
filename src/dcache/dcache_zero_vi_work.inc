#include "../../tests/dcache_zero_vi/layout.h"

    .set noreorder
    .section .text.zero_vi,"ax",@progbits
#ifdef DCACHE_ZERO_FIRST8_GAP
    /* Keep the branch and delay slot at every spacing. Only its target
       changes, so every build has the same code footprint. */
    .macro first8_gap
        b       .Lpad_end\@ - 4 * DCACHE_ZERO_FIRST8_GAP
         nop
        .rept   48
        nop
        .endr
.Lpad_end\@:
    .endm
#endif
    .balign 32
    .globl zero_vi_work
    .ent zero_vi_work
zero_vi_work:
    /* Cached target and victim addresses, uncached trace, dirty flag. */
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
    move    $s1,$a2
    lui     $s2,0xa440
    lw      $s3,NEXT_H($s1)
    move    $s6,$zero
    addiu   $s7,$s1,CHECKPOINTS

    /* Cover all indices before preparing the resident aliases. */
    move    $t0,$a1
    addiu   $t1,$a1,CACHE_BYTES
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,1b
     nop
    sync
    li      $t2,VICTIM_TAG
    move    $t0,$a1
2:  sw      $t2,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,2b
     nop
    bnez    $a3,4f
     move   $t0,$a1
3:  cache   0x19,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,3b
     nop
4:  sync
    lui     $t3,0x2000
    addu    $t0,$a1,$t3
    addu    $t1,$t1,$t3
    lw      $t2,0($t0)
    lw      $t3,-LINE_BYTES($t1)
    sw      $t2,VICTIM_PROBES($s1)
    sw      $t3,VICTIM_PROBES+4($s1)

    lui     $a1,STORE_BYTES >> 16
    addu    $a1,$a1,$s0
    la      $t0,.Lstore_start
    la      $t1,.Lwarm_end
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop

    /* Wait for the same actual halfline edge after preparing the cache. */
    mfc0    $t0,$9
    move    $s4,$t0
    lw      $s5,16($s2)
    li      $t9,2000000
.Llaunch_poll:
    mfc0    $t4,$9
    lw      $v1,16($s2)
    andi    $t1,$v1,0x3fe
    xori    $t1,$t1,LAUNCH_LINE
    bnez    $t1,.Llaunch_next
     andi   $t1,$s5,0x3fe
    xori    $t1,$t1,LAUNCH_LINE-2
    beqz    $t1,.Llaunch_found
     nop
.Llaunch_next:
    move    $s5,$v1
    subu    $t1,$t4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Llaunch_poll
     move   $s4,$t4
    b       .Lreturn
     li     $v0,1
.Llaunch_found:
    mfc0    $t5,$9
    sw      $s4,LAUNCH_EDGE($s1)
    sw      $t5,LAUNCH_EDGE+4($s1)
    sw      $s5,LAUNCH_EDGE+8($s1)
    sw      $v1,LAUNCH_EDGE+12($s1)
    move    $s5,$v1
    b       .Lstore_start
     nop

    .balign 32
.Lstore_start:
    mfc0    $s4,$9
    sw      $s4,STORE_START($s1)
.Lgroup:
    addiu   $t1,$a0,GROUP_BYTES
.Lstores:
    sw      $zero,0($a0)
    sw      $zero,4($a0)
    sw      $zero,8($a0)
    sw      $zero,12($a0)
#ifdef DCACHE_ZERO_FIRST8_GAP
    first8_gap
#endif
    sw      $zero,16($a0)
    sw      $zero,20($a0)
    sw      $zero,24($a0)
    sw      $zero,28($a0)
#ifdef DCACHE_ZERO_FIRST8_GAP
    first8_gap
#endif
    addiu   $a0,$a0,32
    bne     $a0,$t1,.Lstores
     nop
    beq     $a0,$a1,.Lstores_done
     subu   $t3,$a0,$s0
#ifdef DCACHE_ZERO_FIRST8_GAP
    andi    $t0,$t3,0x1fff
    bnez    $t0,.Lbeam_poll
     nop
    sltiu   $t0,$t3,0x6001
    beqz    $t0,.Lbeam_poll
     nop
#else
    andi    $t0,$t3,0xffff
    bnez    $t0,.Lbeam_poll
     nop
#endif
    mfc0    $t0,$9
    sw      $t0,0($s7)
    addiu   $s7,$s7,4

.Lbeam_poll:
    mfc0    $t4,$9
    lw      $v1,16($s2)
    mfc0    $t5,$9
    andi    $t0,$v1,0x3fe
    xori    $t0,$t0,CLOSE_LINE
    or      $t0,$t0,$s6
    bnez    $t0,.Lbeam_next
     nop

    /* Identical observer and H_START store in all three video modes. */
    mfc0    $t6,$9
    sw      $s3,36($s2)
    sync
    lw      $t7,36($s2)
    lw      $t8,16($s2)
    mfc0    $t9,$9
    sw      $s4,CROSS_EDGE($s1)
    sw      $t5,CROSS_EDGE+4($s1)
    sw      $s5,CROSS_EDGE+8($s1)
    sw      $v1,CROSS_EDGE+12($s1)
    sw      $t6,WRITE_LO($s1)
    sw      $t9,WRITE_HI($s1)
    sw      $t3,CURSOR($s1)
    sw      $t7,H_READBACK($s1)
    sw      $t8,LINE_AFTER_WRITE($s1)
    li      $s6,1
.Lbeam_next:
    move    $s5,$v1
    b       .Lgroup
     move   $s4,$t4

.Lstores_done:
    mfc0    $t0,$9
    sync
    mfc0    $t1,$9
    sw      $t0,STORE_END($s1)
    sw      $t1,STORE_SYNC($s1)

    /* These uncached witnesses run outside both timing windows. */
    lui     $t2,0x2000
    addu    $t3,$s0,$t2
    addu    $t4,$a1,$t2
    lw      $t5,0($t3)
    lw      $t6,-CACHE_BYTES($t4)
    lw      $t7,-4($t4)
    sw      $t5,BACKING_PROBES($s1)
    sw      $t6,BACKING_PROBES+4($s1)
    sw      $t7,BACKING_PROBES+8($s1)

    addiu   $t1,$a1,-CACHE_BYTES
    mfc0    $t0,$9
.Ldrain:
    cache   0x01,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$a1,.Ldrain
     nop
    mfc0    $t2,$9
    sync
    mfc0    $t3,$9
    sw      $t0,DRAIN_START($s1)
    sw      $t2,DRAIN_END($s1)
    sw      $t3,DRAIN_SYNC($s1)
    move    $v0,$zero

.Lreturn:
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
.Lwarm_end:
    .end zero_vi_work
