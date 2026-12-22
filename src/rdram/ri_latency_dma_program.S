#include "ri_latency_dma_layout.h"
#include "sp/sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_rld_code, accu_rld_code_end, accu_rld_write, accu_rld_restore
    .globl accu_rld_release, accu_rld_sled_end, accu_rld_load
accu_rld_code:
    sd      $s0,RLD_SAVED+0($a0)
    sd      $s1,RLD_SAVED+8($a0)
    sd      $s2,RLD_SAVED+16($a0)
    sd      $s3,RLD_SAVED+24($a0)
    sd      $s4,RLD_SAVED+32($a0)
    sd      $s5,RLD_SAVED+40($a0)
    sd      $s6,RLD_SAVED+48($a0)
    sd      $s7,RLD_SAVED+56($a0)
    sd      $fp,RLD_SAVED+64($a0)
    move    $s0,$a0
    addiu   $t0,$a1,RLD_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lw      $s1,RLD_ADDRESS($s0)
    lw      $s2,RLD_SEED($s0)
    lw      $s3,RLD_ENTRY($s0)
    lw      $s4,RLD_WRITE($s0)
    lw      $s5,RLD_REQUESTED($s0)
    lw      $s6,RLD_ORIGINAL($s0)
    lw      $t0,0($s2)
    mfc0    $t1,$28
    mfc0    $t2,$29
    sw      $t1,RLD_TAG+8($s0)
    sw      $t2,RLD_TAG+12($s0)
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,RLD_TAG($s0)

    /* Align before applying RI_LATENCY. There are no RI polls between
     * releasing the RSP and observing BREAK or reaching the deadline. */
    lui     $t6,0xa470
    mfc0    $t9,$9
    li      $t7,RLD_EDGE_LIMIT
2:  mfc0    $t0,$9
    lw      $t2,16($t6)
    mfc0    $a1,$9
    subu    $t4,$a1,$t9
    sltu    $t4,$t4,$t7
    beqz    $t4,.Ledge_timeout
     sll    $t4,$t2,15
    bltz    $t4,2b
     nop
3:  move    $t8,$t0
    move    $t3,$t2
    mfc0    $t0,$9
    lw      $t2,16($t6)
    mfc0    $a1,$9
    subu    $t4,$a1,$t9
    sltu    $t4,$t4,$t7
    beqz    $t4,.Ledge_timeout
     sll    $t4,$t2,15
    bgez    $t4,3b
     nop
    sw      $t8,RLD_EDGE($s0)
    sw      $a1,RLD_EDGE+4($s0)
    sw      $t3,RLD_EDGE+8($s0)
    sw      $t2,RLD_EDGE+12($s0)
    lui     $t0,0xa440
    lw      $t0,16($t0)
    sw      $t0,RLD_EDGE+16($s0)
    lw      $t0,RLD_SOURCE($s0)
    lw      $t0,0($t0)           /* Prime the DMA source page before the write. */
    sw      $t0,RLD_EDGE+20($s0)
    addiu   $t1,$a1,RLD_RELEASE_AGE
    move    $a3,$s5
    mfc0    $t2,$9
    sw      $t2,RLD_APPLY($s0)
    beqz    $s4,4f
     nop
accu_rld_write:
    sw      $s5,20($t6)
4:  sync
    lw      $s5,20($t6)
    mfc0    $fp,$9
    lui     $t7,0xa404
    bne     $s5,$a3,.Lreject
     ori    $t0,$zero,1          /* Clear HALT. */
5:  mfc0    $s7,$9
    subu    $t2,$s7,$t1
    bltz    $t2,5b
     nop
accu_rld_release:
    sw      $t0,16($t7)
    sync
    mfc0    $t8,$9
    jr      $s3
     nop

    .rept RLD_SLED_SLOTS
    nop
    .endr
accu_rld_sled_end:
    mfc0    $a0,$9
accu_rld_load:
    lw      $a2,0($s1)
    addu    $a2,$a2,$zero        /* Drain the use before the closing stamp. */
    mfc0    $a1,$9

    move    $t3,$zero
    move    $t4,$zero
6:  mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t5,$t2,0x400
    bnez    $t5,.Lrestore_mode
     move   $v0,$zero
    move    $t3,$t0
    move    $t4,$t1
    subu    $t5,$t1,$t8
    sltiu   $t5,$t5,RLD_IRQ_LIMIT
    bnez    $t5,6b
     nop
    b       .Lrestore_mode
     ori    $v0,$zero,2
.Lreject:
    move    $s7,$zero
    move    $t8,$zero
    move    $a0,$zero
    move    $a1,$zero
    move    $a2,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
    ori     $v0,$zero,3
.Lrestore_mode:
    beqz    $s4,7f
     nop
accu_rld_restore:
    sw      $s6,20($t6)
7:  sync
    lw      $t5,20($t6)
    mfc0    $v1,$9
    /* Report memory is touched only after the original setting is back. */
    sw      $s5,RLD_APPLY+4($s0)
    sw      $fp,RLD_APPLY+8($s0)
    sw      $s7,RLD_RELEASE($s0)
    sw      $t8,RLD_RELEASE+4($s0)
    sw      $a0,RLD_LOAD($s0)
    sw      $a1,RLD_LOAD+4($s0)
    sw      $a2,RLD_LOAD+8($s0)
    sw      $t3,RLD_IRQ($s0)
    sw      $t4,RLD_IRQ+4($s0)
    sw      $t0,RLD_IRQ+8($s0)
    sw      $t1,RLD_IRQ+12($s0)
    sw      $t2,RLD_IRQ+16($s0)
    sw      $t5,RLD_RESTORE($s0)
    sw      $v1,RLD_RESTORE+4($s0)
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,RLD_TAG+4($s0)
    b       .Lreturn
     nop
.Ledge_timeout:
    ori     $v0,$zero,1
.Lreturn:
    lw      $t1,RLD_TAG+8($s0)
    lw      $t2,RLD_TAG+12($s0)
    mtc0    $t1,$28
    mtc0    $t2,$29
    move    $a0,$s0
    ld      $s0,RLD_SAVED+0($a0)
    ld      $s1,RLD_SAVED+8($a0)
    ld      $s2,RLD_SAVED+16($a0)
    ld      $s3,RLD_SAVED+24($a0)
    ld      $s4,RLD_SAVED+32($a0)
    ld      $s5,RLD_SAVED+40($a0)
    ld      $s6,RLD_SAVED+48($a0)
    ld      $s7,RLD_SAVED+56($a0)
    ld      $fp,RLD_SAVED+64($a0)
    jr      $ra
     nop
    .space RLD_CODE_BYTES - (. - accu_rld_code)
accu_rld_code_end:

/* Keep PCR1's offer path and BUSY loop. A short common epilogue publishes
 * its independent BREAK IRQ close to the DMA retirement. */
#undef PCR_RSP_TAIL
#define PCR_RSP_TAIL 12
#define PARCEL_RSP_START accu_rld_rsp
#define PARCEL_RSP_END accu_rld_rsp_end
#define PARCEL_RSP_LENGTH accu_rld_rsp_length
#define PARCEL_RSP_OFFER accu_rld_rsp_offer
#define PARCEL_RSP_BREAK accu_rld_rsp_break
#define PARCEL_RSP_PRE_MARKER accu_rld_rsp_pre_marker
#include "sp/sp_parcel_worker.inc"
    .set pop
