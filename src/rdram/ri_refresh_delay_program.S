#include "ri_refresh_delay_layout.h"
#include "sp/sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl rfd_image,rfd_end,rfd_write,rfd_load,rfd_restore,rfd_release

    .macro edge_to offset
    bal     .Ledge
     nop
    bnez    $v0,.Lrestore_early
     nop
    sw      $t0,RFD_EDGES+\offset($s0)
    sw      $t1,RFD_EDGES+\offset+4($s0)
    sw      $t2,RFD_EDGES+\offset+8($s0)
    .endm

    .macro wait_count dest,gate,tmp
1:  mfc0    \dest,$9
    subu    \tmp,\dest,\gate
    bltz    \tmp,1b
     nop
    .endm

rfd_image:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $ra,72($sp)
    move    $s0,$a0
    li      $s1,RFD_RI
    li      $t3,RFD_CODE
    addiu   $t4,$t3,RFD_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    sync
    lw      $s2,RFD_ORIGINAL($s0)
    lw      $s3,RFD_REQUESTED($s0)
    lw      $s5,RFD_DIRTY($s0)
    lw      $s6,RFD_TARGET($s0)
    lw      $s7,RFD_AGE($s0)
    lw      $fp,RFD_SP($s0)
    lw      $t2,0($s1)
    mfc0    $t1,$9
2:  bal     .Ledge
     nop
    bnez    $v0,.Lreturn       /* No write has been offered yet. */
     nop
    sw      $t0,RFD_EDGES($s0)
    sw      $t1,RFD_EDGES+4($s0)
    sw      $t2,RFD_EDGES+8($s0)
    sll     $t3,$t2,15
    bltz    $t3,2b
     nop

    /* Fig. 37F describes the delay fields independently of BANK.
     * Open the programmed write on a falling-bank anchor with refresh
     * still enabled. Nothing logs to RDRAM until the following edge. */
    addiu   $t4,$t1,128
    wait_count $t8,$t4,$t3
    beqz    $s3,3f
     nop
rfd_write:
    sw      $s3,0($s1)
3:  sync
    lw      $t2,0($s1)
    mfc0    $t9,$9
    move    $t1,$t9
    li      $t3,0xfffeffff
    and     $t4,$t2,$t3
    beqz    $s3,15f
     move   $t6,$s2
    move    $t6,$s3
15: beq     $t4,$t6,4f
     nop
    sw      $t8,RFD_OFFER($s0)
    sw      $t9,RFD_OFFER+4($s0)
    sw      $t2,RFD_OFFER+8($s0)
    b       .Lrestore_early
     ori    $v0,$zero,2
4:  move    $a2,$t2
    bal     .Ledge
     nop
    sw      $t8,RFD_OFFER($s0)
    sw      $t9,RFD_OFFER+4($s0)
    sw      $a2,RFD_OFFER+8($s0)
    bnez    $v0,.Lrestore_early
     nop
    sw      $t0,RFD_EDGES+12($s0)
    sw      $t1,RFD_EDGES+16($s0)
    sw      $t2,RFD_EDGES+20($s0)
    move    $t8,$t1
    edge_to 24
    subu    $t8,$t1,$t8         /* Measured rising-to-falling interval. */
    edge_to 36
    addiu   $t3,$t1,192
    addu    $s4,$t1,$t8         /* Project the next falling edge. */
    sw      $s4,RFD_PREDICT($s0)
    wait_count $t9,$t3,$t6

    /* Warm instruction path only. From here to post-IRQ there are
     * no report, stack, instruction-refill or unrelated data accesses.
     * Both preparations prime the anchor, then SW or a matched padding slot. */
    lw      $t4,12($s1)         /* BANK_STATUS, before the priming operation. */
    li      $t9,RFD_ANCHOR
    mfc0    $t1,$9
    lw      $t0,0($t9)
    beqz    $s5,5f
     nop
    sw      $t0,0($t9)
5:  sync
    mfc0    $t2,$9
    lw      $t3,12($s1)

    addiu   $a0,$s4,-112
    bnez    $s6,6f
     nop
    addiu   $a0,$s4,-240        /* Earlier opening for the edge-only sibling. */
6:  wait_count $t5,$a0,$t8
    lw      $t7,0($s1)
    mfc0    $t6,$9
    addiu   $a0,$s4,-72
    bnez    $s6,7f
     nop
    addiu   $a0,$s4,-192
7:  addu    $s7,$s7,$s4        /* Absolute demand gate. */
    wait_count $s4,$a0,$t8
    lui     $t9,0xa404
rfd_release:
    sw      $fp,16($t9)         /* Write zero in parked-SP controls. */
    sync
    mfc0    $s5,$9
    wait_count $a1,$s7,$t8
    mfc0    $a3,$13
    mfc0    $a1,$9
    beqz    $s6,8f
     move   $v0,$zero
rfd_load:
    lw      $v0,0($s6)
8:  addu    $v0,$v0,$zero
    mfc0    $a2,$9

    beqz    $fp,.Lparked
     move   $s7,$zero           /* Latest pre-IRQ sample. */
9:  mfc0    $fp,$9
    mfc0    $t8,$13
    mfc0    $s6,$9
    andi    $t8,$t8,0x400
    bnez    $t8,.Lpost
     subu   $t8,$s6,$s5
    sltiu   $t8,$t8,RFD_IRQ_LIMIT
    bnez    $t8,9b
     move   $s7,$fp
    b       .Lrestore_early     /* Restore even when the RSP fails to BREAK. */
     ori    $v0,$zero,3

.Lparked:
    beqz    $s6,.Lwitness
     move   $fp,$zero
    move    $s6,$zero
.Lpost:
    mfc0    $t8,$9
    lw      $v1,0($s1)
    mfc0    $t9,$9
    b       .Lfinish
     nop

.Lwitness:
    /* A no-demand sibling observes the projected edge independently.
     * This is a parked-SP visit, so RI is safe to poll here. */
    move    $s6,$t5
10: mfc0    $t8,$9
    lw      $v1,0($s1)
    mfc0    $t9,$9
    xor     $a0,$v1,$t7
    sll     $a0,$a0,15
    bltz    $a0,11f
     subu   $a0,$t9,$a2
    sltiu   $a0,$a0,RFD_EDGE_LIMIT
    bnez    $a0,10b
     move   $s6,$t8
    b       .Lrestore_early
     ori    $v0,$zero,1
11: move    $t8,$s6
    move    $s6,$zero
.Lfinish:
    beqz    $s3,12f
     lui    $a0,1
    and     $a0,$v1,$a0
    or      $a0,$s2,$a0
rfd_restore:
    sw      $a0,0($s1)
12: sync
    lw      $s3,0($s1)
    mfc0    $a0,$9
    sw      $t1,RFD_PREP($s0)
    sw      $t2,RFD_PREP+4($s0)
    sw      $t0,RFD_PREP+8($s0)
    sw      $t4,RFD_PREP+12($s0)
    sw      $t3,RFD_PREP+16($s0)
    sw      $t5,RFD_PRE($s0)
    sw      $t6,RFD_PRE+4($s0)
    sw      $t7,RFD_PRE+8($s0)
    sw      $s4,RFD_RELEASE($s0)
    sw      $s5,RFD_RELEASE+4($s0)
    sw      $a1,RFD_LOAD($s0)
    sw      $a2,RFD_LOAD+4($s0)
    sw      $v0,RFD_LOAD+8($s0)
    sw      $a3,RFD_LOAD+12($s0)
    sw      $s7,RFD_IRQ($s0)
    sw      $fp,RFD_IRQ+4($s0)
    sw      $s6,RFD_IRQ+8($s0)
    sw      $t8,RFD_POST($s0)
    sw      $t9,RFD_POST+4($s0)
    sw      $v1,RFD_POST+8($s0)
    sw      $s3,RFD_RESTORED($s0)
    sw      $a0,RFD_RESTORED+4($s0)
    b       .Lreturn
     move   $v0,$zero
.Lrestore_early:
    /* On a deadline, do not wait on RI or another device to restore. */
    beqz    $s3,.Lreturn
     nop
    sw      $s2,0($s1)
    sync
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     daddiu $sp,$sp,80

/* Last negative opening and first positive return. t8 and above
 * stay live across the preconditioning calls. */
.Ledge:
    move    $t3,$t1
    move    $t4,$t1
    move    $t5,$t2
13: mfc0    $t0,$9
    lw      $t2,0($s1)
    mfc0    $t1,$9
    xor     $t6,$t2,$t5
    sll     $t6,$t6,15
    bltz    $t6,14f
     subu   $t6,$t1,$t4
    sltiu   $t6,$t6,RFD_EDGE_LIMIT
    bnez    $t6,13b
     move   $t3,$t0
    jr      $ra
     ori    $v0,$zero,1
14: move    $t0,$t3
    jr      $ra
     move   $v0,$zero

    .space RFD_CODE_BYTES-(.-rfd_image)
rfd_end:

#define PARCEL_RSP_START rfd_rsp
#define PARCEL_RSP_END rfd_rsp_end
#define PARCEL_RSP_LENGTH rfd_rsp_length
#define PARCEL_RSP_OFFER rfd_rsp_offer
#define PARCEL_RSP_BREAK rfd_rsp_break
#define PARCEL_RSP_PRE_MARKER rfd_rsp_marker
#undef PCR_RSP_TAIL
#define PCR_RSP_TAIL 2
#include "sp/sp_parcel_worker.inc"
    .set pop
