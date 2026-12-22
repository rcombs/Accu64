#include "sp_active_address_layout.h"

    .section .rodata.sp_active_address_program,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32

    /* The three reads are sequential. Neither address read identifies
       the queued payload; the RDRAM sentinels establish that separately. */
    .macro sar_snapshot offset
    mfc0    $t0,$9
    lw      $t1,16($a2)
    lw      $t2,4($a2)
    lw      $t3,0($a2)
    mfc0    $t4,$9
    sw      $t0,\offset($a0)
    sw      $t1,\offset+4($a0)
    sw      $t2,\offset+8($a0)
    sw      $t3,\offset+12($a0)
    sw      $t4,\offset+16($a0)
    .endm

    .macro sar_offer value,reg,offset
    mfc0    $t0,$9
    sw      \value,\reg($a2)
    mfc0    $t1,$9
    sw      $t0,\offset($a0)
    sw      $t1,\offset+4($a0)
    .endm

    .macro sar_wait_age age
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a3
    sltiu   $t0,$t0,\age
    bnez    $t0,1b
     nop
    .endm

    .macro sar_wait_idle
1:  lw      $t0,16($a2)
    andi    $t0,$t0,12
    beqz    $t0,2f
     mfc0   $t1,$9
    subu    $t1,$t1,$a3
    sltiu   $t1,$t1,4096
    bnez    $t1,1b
     nop
    b       .Lreturn
     nop
2:
    .endm

    .globl sar_image, sar_end, sar_start, sar_compact, sar_mem, sar_dram, sar_length
sar_image:
    li      $t0,SAR_CODE
    addiu   $t1,$t0,sar_end-sar_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lw      $a1,SAR_MODE($a0)
    lui     $a2,0xa404
    li      $v0,SAR_NEXT_LOCAL
    li      $v1,SAR_NEXT_RAM
    li      $t8,SAR_NEXT_BYTES-1
    li      $t9,SAR_PRIMARY_BYTES-1

    /* SGI RSP Programmer's Guide, Table 4-6 and DMA Write pp. 96–97.
       WR_LEN offers an outgoing transfer on the staged address pair.
       The wait gates separate the stores without defining their outcome. */
    mfc0    $t0,$9
sar_start:
    sw      $t9,12($a2)
    mfc0    $a3,$9
    sw      $t0,SAR_LAUNCH($a0)
    sw      $a3,SAR_LAUNCH+4($a0)
    li      $t1,SAR_DRAINED
    beq     $a1,$t1,.Ldrain_first
     nop
    sar_wait_age 64
    b       .Lfirst
     nop
.Ldrain_first:
    sar_wait_idle
.Lfirst:
    sar_snapshot SAR_BEFORE_MEM
    beqz    $a1,.Lcompact
     nop
sar_mem:
    sar_offer $v0,0,SAR_ISSUE_MEM
    sar_wait_age 144
    sar_snapshot SAR_BEFORE_DRAM
sar_dram:
    sar_offer $v1,4,SAR_ISSUE_DRAM
    li      $t1,SAR_LATE_LENGTH
    beq     $a1,$t1,.Ldrain_next
     nop
    sar_wait_age 224
    b       .Llength
     nop
.Ldrain_next:
    sar_wait_idle
.Llength:
    sar_snapshot SAR_BEFORE_LENGTH
sar_length:
    sar_offer $t8,12,SAR_ISSUE_LENGTH
    b       .Lsample
     nop

.Lcompact:
    mfc0    $t0,$9
sar_compact:
    sw      $v0,0($a2)
    sw      $v1,4($a2)
    sw      $t8,12($a2)
    mfc0    $t1,$9
    sw      $t0,SAR_ISSUE_MEM($a0)
    sw      $t1,SAR_ISSUE_MEM+4($a0)
.Lsample:
    sar_snapshot SAR_AFTER_LENGTH
    ori     $t0,$zero,1
    sw      $t0,SAR_DONE($a0)
.Lreturn:
    jr      $ra
     nop

    .balign 32
sar_end:
    .set pop
