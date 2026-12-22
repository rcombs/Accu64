#include "../../tests/rdp_dma_start/layout.h"
#include "rdp_dma_suffix_layout.h"
#include "rdp_dma_late_refill_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.rdp_dma_late_refill_program,"a",@progbits
    .balign 4
    .globl accu_rsp_late_refill, accu_rsp_late_refill_end
    .globl accu_rsp_late_offer, accu_rsp_late_break
/* This tail follows the DSS3 short-IMEM idle marker at its original PC. */
accu_rsp_late_refill:
    ori     $5,$0,LATE_WORK
    or      $7,$0,$0
1:  addu    $7,$7,$5
    addiu   $5,$5,-1
    bnez    $5,1b
     nop
    sw      $7,OUTPUT_SUM($0)

    ori     $3,$0,SUFFIX_DMEM_LOCAL
    lw      $2,SUFFIX_DMEM_INPUT($0)
    ori     $4,$0,SUFFIX_DMEM_BYTES-1
    mtc0    $3,$0
    mtc0    $2,$1
    lui     $6,64               /* SIG6 immediately before the offer. */
    lui     $7,256              /* SIG7 immediately after the offer. */
    mtc0    $6,$4
accu_rsp_late_offer:
    mtc0    $4,$2
    mtc0    $7,$4
2:  mfc0    $5,$6
    bnez    $5,2b
     lui    $6,2
    mtc0    $6,$4               /* Clear SIG4 after the first local idle read. */
accu_rsp_late_break:
    break   0
     nop
accu_rsp_late_refill_end:

    .set mips3
    .balign 32
    .macro late_cpu prefix, single
    .globl \prefix\()_refill, \prefix\()_refill_end
    .globl \prefix\()_release, \prefix\()_wb0, \prefix\()_wb1, \prefix\()_read
/* Both CACHE operations and both modes execute at fixed cached PCs.
   Quiet visits use the same release and publisher with deferred SP reads. */
\prefix\()_refill:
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
    bal     1f
     nop
1:  addiu   $t0,$ra,\prefix\()_refill-1b
    addiu   $t1,$t0,\prefix\()_refill_end-\prefix\()_refill
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    move    $s0,$a0
    lui     $s1,0xa404
    lw      $s3,LATE_ADDRESS($s0)
    lw      $a1,LATE_DEADLINE($s0)
    lw      $a2,LATE_GAP($s0)
    lw      $s4,LATE_OBSERVE_AFTER($s0)
    .if \single
    b       .Lsingle_prime\@
     nop
    .space  21 * 4
    .else
    lui     $t0,LATE_NEW_HI
    sw      $t0,0($s3)
    addiu   $t0,$t0,1
    sw      $t0,4($s3)
    addiu   $t0,$t0,1
    sw      $t0,8($s3)
    addiu   $t0,$t0,1
    sw      $t0,12($s3)
    addiu   $t0,$t0,1
    sw      $t0,16($s3)
    addiu   $t0,$t0,1
    sw      $t0,20($s3)
    addiu   $t0,$t0,1
    sw      $t0,24($s3)
    addiu   $t0,$t0,1
    sw      $t0,28($s3)
    sync
    lui     $t0,0x2000
    or      $t0,$t0,$s3
    lw      $t1,0($t0)
    lw      $t2,16($t0)
    sw      $t1,LATE_BACKING($s0)
    sw      $t2,LATE_BACKING+4($s0)
    .endif
.Lprimed\@:
    lw      $t8,16($s1)
    sw      $t8,LATE_INITIAL($s0)
    move    $s5,$zero
    addiu   $s7,$s0,LATE_TRACE
    move    $v0,$zero
    ori     $t5,$zero,1
3:  mfc0    $t0,$9
    subu    $t1,$t0,$a1
    bltz    $t1,3b
     nop
    mfc0    $s6,$9
\prefix\()_release:
    sw      $t5,16($s1)
    sync
    mfc0    $t0,$9
    sw      $s6,LATE_RELEASE($s0)
    sw      $t0,LATE_RELEASE+4($s0)
    addu    $s2,$s6,$a2
    addu    $s4,$s6,$s4
    lui     $t9,%hi(LATE_LIMIT)
    addu    $t9,$t9,$s6

.Lnext\@:
    mfc0    $t0,$9
    andi    $t2,$t8,3
    ori     $t3,$zero,3
    bnez    $s5,.Lcheck\@
     nop
    bgez    $a2,.Ldeadline\@
     subu   $t1,$t0,$s2
    bne     $t2,$t3,.Lsample\@
     nop
    b       .Lpublish\@
     nop
.Ldeadline\@:
    bltz    $t1,.Lsample\@
     nop

.Lpublish\@:
    mfc0    $t0,$9
\prefix\()_wb0:
    cache   0x19,0($s3)
    mfc0    $t1,$9
    mfc0    $t4,$9
\prefix\()_wb1:
    .if \single
    cache   0x19,0($a3)
    .else
    cache   0x19,16($s3)
    .endif
    mfc0    $t5,$9
    sync
    mfc0    $t6,$9
    .if \single
    b       .Lsingle_ordered\@
     nop
    .space  3 * 4
    .else
    sw      $t0,LATE_WRITEBACK($s0)
    sw      $t1,LATE_WRITEBACK+4($s0)
    sw      $t4,LATE_WRITEBACK+8($s0)
    sw      $t5,LATE_WRITEBACK+12($s0)
    sw      $t6,LATE_ORDERED($s0)
    .endif
.Lrecorded\@:
    ori     $s5,$zero,1
.Lcheck\@:
    beq     $t2,$t3,.Ldone\@
     nop
.Lsample\@:
    mfc0    $t0,$9
    subu    $t1,$t0,$t9
    bgez    $t1,.Lreturn\@
     subu   $t1,$t0,$s4
    bltz    $t1,.Lnext\@
     nop
    mfc0    $t0,$9
\prefix\()_read:
    lw      $t1,16($s1)
    mfc0    $t2,$9
    beq     $t1,$t8,.Lsame\@
     nop
    sltiu   $t3,$v0,LATE_SAMPLES
    beqz    $t3,.Lreturn\@
     nop
    sw      $s6,0($s7)
    sw      $t0,4($s7)
    sw      $t1,8($s7)
    sw      $t2,12($s7)
    addiu   $s7,$s7,16
    addiu   $v0,$v0,1
    move    $t8,$t1
.Lsame\@:
    b       .Lnext\@
     move   $s6,$t0
.Ldone\@:
    sw      $s5,LATE_COMPLETE($s0)
.Lreturn\@:
    sw      $v0,LATE_USED($s0)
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
    .if \single
.Lsingle_prime\@:
    lw      $a3,LATE_SINGLE_SHAM($s0)
    lw      $t0,0($a3)
    lui     $t0,LATE_NEW_HI
    sw      $t0,0($s3)
    addiu   $t0,$t0,1
    sw      $t0,4($s3)
    addiu   $t0,$t0,1
    sw      $t0,8($s3)
    addiu   $t0,$t0,1
    sw      $t0,12($s3)
    sync

    /* Recheck the selected backing after it has been dirtied. The
       other prior words were captured before the video anchor. */
    lui     $t0,LATE_UNCACHED_HI
    or      $t0,$t0,$s3
    andi    $t1,$s3,LATE_DONOR_PAGE_OFFSET
    addu    $t1,$t1,$s0
    lw      $t2,0($t0)
    lw      $t3,4($t0)
    lw      $t4,8($t0)
    lw      $t5,12($t0)
    sw      $t2,LATE_SINGLE_PRIOR-LATE_INSIDE_LINE($t1)
    sw      $t3,LATE_SINGLE_PRIOR-LATE_INSIDE_LINE+4($t1)
    sw      $t4,LATE_SINGLE_PRIOR-LATE_INSIDE_LINE+8($t1)
    sw      $t5,LATE_SINGLE_PRIOR-LATE_INSIDE_LINE+12($t1)
    sw      $t2,LATE_BACKING($s0)
    lw      $t2,16($t0)
    sw      $t2,LATE_BACKING+4($s0)

    mfc0    $t1,$28
    mfc0    $t2,$29
    nop
    cache   0x05,0($s3)
    nop
    nop
    nop
    mfc0    $t3,$28
    nop
    sw      $t3,LATE_SINGLE_DIRTY_TAG($s0)
    cache   0x05,0($a3)
    nop
    nop
    nop
    mfc0    $t3,$28
    nop
    sw      $t3,LATE_SINGLE_CLEAN_TAG($s0)
    mtc0    $t1,$28
    mtc0    $t2,$29
    nop
    b       .Lprimed\@
     move   $v1,$t0

.Lsingle_ordered\@:
    mfc0    $t7,$9
    .globl \prefix\()_ordered_read
\prefix\()_ordered_read:
    lw      $a0,0($v1)
    mfc0    $a3,$9
    sw      $t7,LATE_SINGLE_READ($s0)
    sw      $a3,LATE_SINGLE_READ+4($s0)
    sw      $a0,LATE_SINGLE_READ_VALUE($s0)
    sw      $t0,LATE_WRITEBACK($s0)
    sw      $t1,LATE_WRITEBACK+4($s0)
    sw      $t4,LATE_WRITEBACK+8($s0)
    sw      $t5,LATE_WRITEBACK+12($s0)
    sw      $t6,LATE_ORDERED($s0)
    b       .Lrecorded\@
     nop
    .endif
    .balign 32
\prefix\()_refill_end:
    .endm

    late_cpu accu_cpu_late, 0
    late_cpu accu_cpu_single_late, 1
