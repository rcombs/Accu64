#include "sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.121.sp_parcel_refill,"a",@progbits
    .balign 32
    .globl accu_pcr_cpu, accu_pcr_cpu_end, accu_pcr_gate, accu_pcr_release, accu_pcr_sled_end, accu_pcr_load
accu_pcr_cpu:
    sd      $s0,PCR_SAVED+0($a0)
    sd      $s1,PCR_SAVED+8($a0)
    sd      $s2,PCR_SAVED+16($a0)
    sd      $s3,PCR_SAVED+24($a0)
    sd      $s4,PCR_SAVED+32($a0)
    sd      $s5,PCR_SAVED+40($a0)
    sd      $s6,PCR_SAVED+48($a0)
    sd      $s7,PCR_SAVED+56($a0)
    move    $s0,$a0
#ifdef PCR_SHORT_PACKET
    .globl accu_short_packet_warm_limit
accu_short_packet_warm_limit:
#endif
    addiu   $t0,$a1,PCR_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lw      $s1,PCR_READ_ADDRESS($s0)
    lw      $s2,PCR_SEED($s0)
    lw      $s3,PCR_ENTRY($s0)
    lw      $s4,PCR_RELEASE_WORD($s0)
    lw      $s5,PCR_EXPECT_IRQ($s0)
    lw      $t0,0($s2)          /* Warm the selected tag before the beam gate. */
    mfc0    $t1,$28
    mfc0    $t2,$29
    sw      $t1,PCR_TAG+8($s0)
    sw      $t2,PCR_TAG+12($s0)
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,PCR_TAG($s0)

    lui     $t6,0xa440
    lui     $t7,0xa404
    mfc0    $t9,$9
    lui     $a3,%hi(PCR_FIELD_LIMIT)
    addiu   $a3,$a3,%lo(PCR_FIELD_LIMIT)
    lw      $t0,16($t6)
    move    $s6,$t9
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
    beqz    $t4,.Lbeam_fail
     move   $t0,$t2
    b       .Lbeam
     move   $s6,$t1
.Lbeam_fail:
#ifdef PCR_SHORT_PACKET
    .globl accu_short_packet_timeout
accu_short_packet_timeout:
#endif
    b       .Lrestore
     ori    $v0,$zero,1
.Lanchor:
    sw      $t0,PCR_EDGE($s0)
    sw      $t2,PCR_EDGE+4($s0)
    sw      $s6,PCR_EDGE+8($s0)
    sw      $t3,PCR_EDGE+12($s0)
accu_pcr_gate:
    addiu   $t1,$t3,PCR_RELEASE_AGE
#ifdef PCR_SHORT_PACKET
    b       .Lshort_prime
     nop
    nop
    nop
#else
2:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,2b
     nop
#endif
accu_pcr_release:
    sw      $s4,16($t7)
    sync
    mfc0    $s7,$9
    jr      $s3
     nop

    .rept PCR_SLED_SLOTS
    nop
    .endr
accu_pcr_sled_end:
    mfc0    $a0,$9
accu_pcr_load:
    lw      $a2,0($s1)
    addu    $a2,$a2,$zero       /* Retire the result before the closing stamp. */
    mfc0    $a1,$9

    move    $t3,$zero           /* Last negative start/end and first positive. */
    move    $t4,$zero
    move    $t0,$zero
    move    $t1,$zero
    beqz    $s5,.Lpublish
     move   $t2,$zero
3:  mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t5,$t2,0x400
    bnez    $t5,.Lpublish
     subu   $t5,$t1,$s7
    move    $t3,$t0
    sltiu   $t5,$t5,PCR_IRQ_LIMIT
    bnez    $t5,3b
     move   $t4,$t1

.Lpublish:
    sw      $s6,PCR_RELEASE($s0)
    sw      $s7,PCR_RELEASE+4($s0)
    sw      $a0,PCR_LOAD($s0)
    sw      $a1,PCR_LOAD+4($s0)
    sw      $a2,PCR_LOAD+8($s0)
    sw      $t3,PCR_IRQ($s0)
    sw      $t4,PCR_IRQ+4($s0)
    sw      $t0,PCR_IRQ+8($s0)
    sw      $t1,PCR_IRQ+12($s0)
    sw      $t2,PCR_IRQ+16($s0)
    cache   0x05,0($s2)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,PCR_TAG+4($s0)
    move    $v0,$zero
.Lrestore:
    lw      $t1,PCR_TAG+8($s0)
    lw      $t2,PCR_TAG+12($s0)
    mtc0    $t1,$28
    mtc0    $t2,$29
    move    $a0,$s0
    ld      $s0,PCR_SAVED+0($a0)
    ld      $s1,PCR_SAVED+8($a0)
    ld      $s2,PCR_SAVED+16($a0)
    ld      $s3,PCR_SAVED+24($a0)
    ld      $s4,PCR_SAVED+32($a0)
    ld      $s5,PCR_SAVED+40($a0)
    ld      $s6,PCR_SAVED+48($a0)
    ld      $s7,PCR_SAVED+56($a0)
    jr      $ra
     nop
#ifdef PCR_SHORT_PACKET
.Lshort_prime:
    .globl accu_short_packet_original_primer
accu_short_packet_original_primer:
    /* Same gate and timed PCs as PCR1. Replace both rows before the
       final gate so the beam wait cannot age the preparations. */
    addiu   $t8,$t1,-SHORT_PRIME_LEAD
6:  mfc0    $t0,$9
    subu    $t2,$t0,$t8
    bltz    $t2,6b
     nop
    /* Observe BANK in this launch's beam aperture, before the row primers.
       The caller's earlier RI read may precede a wait of an entire field. */
    lui     $t4,0xa470
    lw      $t4,16($t4)
    sw      $t4,SHORT_LAUNCH_RI($s0)
    lw      $t8,SHORT_PRIME_SOURCE($s0)
    li      $t5,0xa0000000|SHORT_DEMAND
    mfc0    $t0,$9
    lw      $t2,SHORT_ROW_BYTES($t8)
    lw      $t3,SHORT_ROW_BYTES($t5)
    lw      $t2,0($t8)
    lw      $t3,0($t5)
    mfc0    $t4,$9
    sw      $t0,SHORT_PRIME_REPORT($s0)
    sw      $t4,SHORT_PRIME_REPORT+4($s0)
    sw      $t2,SHORT_PRIME_REPORT+8($s0)
    sw      $t3,SHORT_PRIME_REPORT+12($s0)
7:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,7b
     nop
    b       accu_pcr_release
     nop
#endif
    .space PCR_CODE_BYTES - (. - accu_pcr_cpu)
accu_pcr_cpu_end:

#define PARCEL_RSP_START accu_pcr_rsp
#define PARCEL_RSP_END accu_pcr_rsp_end
#define PARCEL_RSP_LENGTH accu_pcr_rsp_length
#define PARCEL_RSP_OFFER accu_pcr_rsp_offer
#define PARCEL_RSP_BREAK accu_pcr_rsp_break
#define PARCEL_RSP_PRE_MARKER accu_pcr_pre_marker
#include "sp_parcel_worker.inc"
    .set pop
