#include "sp_dirty_refill_layout.h"
#include "sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.sp_dirty_refill_images,"a",@progbits

    .macro dwc_tag output
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,\output($s0)
    .endm

    .balign 32
    .globl accu_dwc_cpu, accu_dwc_cpu_end, accu_dwc_release, accu_dwc_sled_end
    .globl accu_dwc_demand, accu_dwc_successor
accu_dwc_cpu:
    sd      $s0,DWC_SAVED+0($a0)
    sd      $s1,DWC_SAVED+8($a0)
    sd      $s2,DWC_SAVED+16($a0)
    sd      $s3,DWC_SAVED+24($a0)
    sd      $s4,DWC_SAVED+32($a0)
    sd      $s5,DWC_SAVED+40($a0)
    sd      $s6,DWC_SAVED+48($a0)
    sd      $s7,DWC_SAVED+56($a0)
    move    $s0,$a0
    addiu   $t0,$a1,DWC_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lw      $s1,DWC_ADDRESS($s0)
    lw      $s2,DWC_VICTIM($s0)
    lw      $s3,DWC_NEXT($s0)
    lw      $s4,DWC_ENTRY($s0)
    lw      $t2,DWC_SHAM($s0)
    lw      $t1,DWC_DIRTY($s0)
    lw      $t0,0($t2)
    mfc0    $t4,$28
    mfc0    $t5,$29
    sw      $t4,DWC_SAVED_TAGS($s0)
    sw      $t5,DWC_SAVED_TAGS+4($s0)

    /* Same cached word and valid victim tag. Publish the clean seed only. */
    li      $t0,DWC_VICTIM_WORD
    sw      $t0,0($s2)
    bnez    $t1,2f
     nop
    cache   0x19,0($s2)
2:  sync
    lui     $t2,0x2000
    or      $t2,$t2,$s2
    lw      $t0,0($t2)
    sw      $t0,DWC_BACKING($s0)
    lw      $t0,0($s2)
    sw      $t0,DWC_BACKING+4($s0)
    dwc_tag DWC_TAG

    lui     $t6,0xa440
    lui     $t7,0xa404
    mfc0    $t9,$9
    li      $a3,PCR_FIELD_LIMIT
    lw      $t0,16($t6)
    move    $s5,$t9
.Lbeam:
    mfc0    $t1,$9
    lw      $t2,16($t6)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
    xori    $t4,$t4,PCR_LINE-2
    andi    $t5,$t2,0x3fe
    xori    $t5,$t5,PCR_LINE
    or      $t4,$t4,$t5
    beqz    $t4,.Lanchor
     subu   $t4,$t3,$t9
    sltu    $t4,$t4,$a3
    beqz    $t4,.Lrestore
     ori    $v0,$zero,1
    move    $t0,$t2
    b       .Lbeam
     move   $s5,$t1

.Lanchor:
    sw      $t0,DWC_EDGE($s0)
    sw      $t2,DWC_EDGE+4($s0)
    sw      $s5,DWC_EDGE+8($s0)
    sw      $t3,DWC_EDGE+12($s0)
    addiu   $t1,$t3,PCR_RELEASE_AGE
3:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,3b
     nop
    ori     $t0,$zero,1
accu_dwc_release:
    sw      $t0,16($t7)
    sync
    mfc0    $s7,$9
    jr      $s4
     nop
    .rept DWC_SLED_SLOTS
    nop
    .endr
accu_dwc_sled_end:
    mfc0    $a0,$9
accu_dwc_demand:
    lw      $a2,0($s1)
    addu    $a2,$a2,$zero
    mfc0    $a1,$9

    mfc0    $t6,$9
accu_dwc_successor:
    lw      $t8,0($s3)
    addu    $t8,$t8,$zero
    mfc0    $t7,$9

    /* Retain both CPU responses through the Cause-only wait. */
    move    $t3,$zero
    move    $t4,$zero
4:  mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t5,$t2,0x400
    bnez    $t5,.Lpublish
     subu   $t5,$t1,$s7
    move    $t3,$t0
    sltiu   $t5,$t5,PCR_IRQ_LIMIT
    bnez    $t5,4b
     move   $t4,$t1

.Lpublish:
    /* Raw MI is observed after the Cause aperture and before any exports. */
    lui     $t5,0xa430
    mfc0    $s4,$9
    lw      $s5,8($t5)
    mfc0    $v1,$9
    sw      $s6,DWC_RELEASE($s0)
    sw      $s7,DWC_RELEASE+4($s0)
    sw      $a0,DWC_DEMAND($s0)
    sw      $a1,DWC_DEMAND+4($s0)
    sw      $a2,DWC_DEMAND+8($s0)
    sw      $t6,DWC_SUCCESSOR($s0)
    sw      $t7,DWC_SUCCESSOR+4($s0)
    sw      $t8,DWC_SUCCESSOR+8($s0)
    sw      $t3,DWC_IRQ($s0)
    sw      $t4,DWC_IRQ+4($s0)
    sw      $t0,DWC_IRQ+8($s0)
    sw      $t1,DWC_IRQ+12($s0)
    sw      $t2,DWC_IRQ+16($s0)
    sw      $s4,DWC_RAW_MI($s0)
    sw      $v1,DWC_RAW_MI+4($s0)
    sw      $s5,DWC_RAW_MI+8($s0)
    dwc_tag DWC_TAG+4
    move    $v0,$zero

.Lrestore:
    lw      $t1,DWC_SAVED_TAGS($s0)
    lw      $t2,DWC_SAVED_TAGS+4($s0)
    mtc0    $t1,$28
    mtc0    $t2,$29
    move    $a0,$s0
    ld      $s0,DWC_SAVED+0($a0)
    ld      $s1,DWC_SAVED+8($a0)
    ld      $s2,DWC_SAVED+16($a0)
    ld      $s3,DWC_SAVED+24($a0)
    ld      $s4,DWC_SAVED+32($a0)
    ld      $s5,DWC_SAVED+40($a0)
    ld      $s6,DWC_SAVED+48($a0)
    ld      $s7,DWC_SAVED+56($a0)
    jr      $ra
     nop
    .space DWC_CODE_BYTES - (. - accu_dwc_cpu)
accu_dwc_cpu_end:

#define PARCEL_RSP_START accu_dwc_rsp
#define PARCEL_RSP_END accu_dwc_rsp_end
#define PARCEL_RSP_LENGTH accu_dwc_rsp_length
#define PARCEL_RSP_OFFER accu_dwc_rsp_offer
#define PARCEL_RSP_BREAK accu_dwc_rsp_break
#define PARCEL_RSP_PRE_MARKER accu_dwc_rsp_pre_marker
#include "sp_parcel_worker.inc"
    .set pop
