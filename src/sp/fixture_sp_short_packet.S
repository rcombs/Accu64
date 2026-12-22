#include "sp_short_packet_layout.h"

/* Link an overlay-local copy at the original PCR1 runtime addresses. */
#define PCR_SHORT_PACKET
#define accu_pcr_cpu accu_short_packet_cpu
#define accu_pcr_cpu_end accu_short_packet_cpu_end
#define accu_pcr_gate accu_short_packet_gate
#define accu_pcr_release accu_short_packet_release
#define accu_pcr_sled_end accu_short_packet_sled_end
#define accu_pcr_load accu_short_packet_load
#define accu_pcr_rsp accu_short_packet_rsp
#define accu_pcr_rsp_end accu_short_packet_rsp_end
#define accu_pcr_rsp_length accu_short_packet_rsp_length
#define accu_pcr_rsp_offer accu_short_packet_rsp_offer
#define accu_pcr_rsp_break accu_short_packet_rsp_break
#define accu_pcr_pre_marker accu_short_packet_pre_marker
#include "fixture_sp_parcel_refill.S"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.122.sp_row_cross,"a",@progbits
    .balign 32
    .globl accu_short_row_primer, accu_short_row_primer_end
accu_short_row_primer:
    /* Installed after the SPC2 image. All MMIO here precedes the
       clean primers and the release store. Hold a fresh low-to-high
       RI BANK edge inside the already closed scanout configuration. */
    lui     $t7,0xa470
    mfc0    $v0,$9
    li      $a3,ROW_EDGE_LIMIT
    lw      $v1,ROW_TIMEOUT_PC($s0)
1:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$v0
    sltu    $t4,$t4,$a3
    beqz    $t4,5f
     sll    $t4,$t2,15
    bltz    $t4,1b
     nop
2:  move    $s6,$t0
    move    $t9,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$v0
    sltu    $t4,$t4,$a3
    beqz    $t4,5f
     sll    $t4,$t2,15
    bgez    $t4,2b
     nop
    sw      $s6,ROW_EDGE_LO($s0)
    sw      $t1,ROW_EDGE_HI($s0)
    sw      $t9,ROW_RI_LO($s0)
    sw      $t2,ROW_RI_HI($s0)
    sw      $t2,SHORT_LAUNCH_RI($s0)
    addiu   $t1,$t1,ROW_RELEASE_AGE
    addiu   $t6,$t1,-ROW_PRIME_LEAD
    lw      $t8,ROW_SP_FIRST($s0)
    lw      $t9,ROW_CPU_FIRST($s0)
    lw      $t5,ROW_SP_LAST($s0)
    lw      $a3,ROW_CPU_LAST($s0)
    lw      $v1,ROW_RELEASE_PC($s0)
    lui     $t7,0xa404
    lw      $a0,ROW_SP_NEUTRAL($s0)
    lw      $a1,ROW_CPU_NEUTRAL($s0)
3:  mfc0    $t0,$9
    subu    $t2,$t0,$t6
    bltz    $t2,3b
     nop
    lw      $t2,0($a0)
    lw      $t3,0($a1)
    lw      $t2,0($t8)
    lw      $t3,0($t9)
    addiu   $t6,$t1,-ROW_SP_LEAD
6:  mfc0    $t8,$9
    subu    $t2,$t8,$t6
    bltz    $t2,6b
     nop
    lw      $t2,0($t5)
    addu    $t2,$t2,$zero
    mfc0    $t9,$9
    addiu   $t6,$t1,-ROW_CPU_LEAD
7:  mfc0    $t5,$9
    subu    $t3,$t5,$t6
    bltz    $t3,7b
     nop
    lw      $t3,0($a3)
    addu    $t3,$t3,$zero
    mfc0    $t4,$9
    sw      $t0,SHORT_PRIME_REPORT($s0)
    sw      $t4,SHORT_PRIME_REPORT+4($s0)
    sw      $t2,SHORT_PRIME_REPORT+8($s0)
    sw      $t3,SHORT_PRIME_REPORT+12($s0)
    sw      $t8,ROW_SP_PRIME_LO($s0)
    sw      $t9,ROW_SP_PRIME_HI($s0)
    sw      $t5,ROW_CPU_PRIME_LO($s0)
4:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,4b
     nop
5:  jr      $v1
     nop
accu_short_row_primer_end:
#include "sp_short_predecessor_program.inc"
    .set pop
