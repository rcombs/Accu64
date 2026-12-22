#include "si_posted_read.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_timing.si_posted_read_program,"ax",@progbits
    .balign 32
    .globl accu_si_posted_read_access
    .ent accu_si_posted_read_access
/* a0: result, a1: read address (null for write-only),
   a2: requested Count offset, a3: issue the posted write. */
accu_si_posted_read_access:
    addiu   $sp,$sp,-48
    sd      $s0, 0($sp)
    sd      $s1, 8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)

    /* Warm the entire bounded measurement and return path before
       placing the first Count stamp. */
    lui     $t9,%hi(accu_si_posted_read_access)
    addiu   $t9,$t9,%lo(accu_si_posted_read_access)
    lui     $v0,%hi(.Lposted_end)
    addiu   $v0,$v0,%lo(.Lposted_end)
.Lwarm:
    cache   0x14,0($t9)
    addiu   $t9,$t9,32
    sltu    $v1,$t9,$v0
    bnez    $v1,.Lwarm
     nop

    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $t9,0xbfc007c0
    li      $v1,SI_POSTED_TAG
    beqz    $a3,1f
     nop
    mfc0    $t0,$9
    b       2f
     sw     $v1,0($t9)
1:  mfc0    $t0,$9
    b       2f
     nop
2:  mfc0    $t1,$9
    lw      $t2,24($s0)
    mfc0    $t3,$9
    beqz    $a1,.Lwrite_only
     addiu  $t9,$a2,-SI_POSTED_SAMPLE_LEAD
    blez    $t9,4f
     nop
3:  mfc0    $v0,$9
    subu    $v0,$v0,$t1
    sltu    $v0,$v0,$t9
    bnez    $v0,3b
     nop
4:  mfc0    $s2,$9
    lw      $s3,24($s0)
    lw      $s4,8($s1)
5:  mfc0    $v0,$9
    subu    $v0,$v0,$t1
    sltu    $v0,$v0,$a2
    bnez    $v0,5b
     nop

    /* Every measured read uses this same LW and dependency. */
    mfc0    $s5,$9
    lw      $t4,0($a1)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    lw      $t6,24($s0)
    lw      $t7,8($s1)
    mfc0    $t8,$9
    sw      $s2,SI_POSTED_PRE_LO($a0)
    sw      $s3,SI_POSTED_PRE_STATUS($a0)
    sw      $s4,SI_POSTED_PRE_MI($a0)
    sw      $s5,SI_POSTED_READ_LO($a0)
    sw      $t4,SI_POSTED_VALUE($a0)
    sw      $t5,SI_POSTED_READ_HI($a0)
    sw      $t6,SI_POSTED_POST_STATUS($a0)
    sw      $t7,SI_POSTED_POST_MI($a0)
    b       7f
     sw     $t8,SI_POSTED_POST_HI($a0)

.Lwrite_only:
    /* Record one lower-bound witness with the still-warm code and
       registers before the C collector can touch its stack or report. */
1:  mfc0    $s2,$9
    subu    $v0,$s2,$t1
    sltiu   $v0,$v0,SI_POSTED_IRQ_MIN
    bnez    $v0,1b
     nop
    lw      $s3,24($s0)
    lw      $s4,8($s1)
    mfc0    $s5,$9
    sw      $s2,SI_POSTED_PRE_LO($a0)
    sw      $s3,SI_POSTED_PRE_STATUS($a0)
    sw      $s4,SI_POSTED_PRE_MI($a0)
    sw      $s5,SI_POSTED_POST_HI($a0)
7:  sw      $t0,SI_POSTED_OFFER_LO($a0)
    sw      $t1,SI_POSTED_OFFER_HI($a0)
    sw      $t2,SI_POSTED_ACCEPT_STATUS($a0)
    sw      $t3,SI_POSTED_ACCEPT_HI($a0)

    ld      $s0, 0($sp)
    ld      $s1, 8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
.Lposted_end:
    .if .Lposted_end - accu_si_posted_read_access > 0x4000
    .error "Posted SI measurement aliases its own I-cache lines"
    .endif
    .end accu_si_posted_read_access
