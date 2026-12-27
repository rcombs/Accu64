#include "rdram_three_layout.h"
#include "rdram_grant_order.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.rdram_three_cpu,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_rtc_cpu, accu_rtc_cpu_end, accu_rtc_open, accu_rtc_owner_start, accu_rtc_release
    .globl accu_rtc_follower, accu_rtc_extend, accu_rtc_demand, accu_rtc_probe
accu_rtc_cpu:
    addiu   $sp,$sp,-80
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
    lw      $s2,RTC_CPU_TARGET($a0)
    lw      $s3,RTC_CPU_AGE($a0)
    lw      $s4,RTC_OWNER_END($a0)
    lw      $s5,RTC_DP_START($a0)
    lw      $s6,RTC_DP_END($a0)
    lw      $s7,RTC_DP_AGE($a0)
    lw      $fp,RTC_ORIGIN($a0)
    lw      $a3,RTC_PHASE($a0)
    lw      $ra,RTC_PROBE($a0)
    lw      $a0,RTC_PRIME($a0)

    move    $t1,$a2
    addiu   $t0,$a2,accu_rtc_cpu_end-accu_rtc_cpu
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop

    lui     $s0,0xa404
    lui     $s1,0xa410
    lw      $v0,0($a0)              /* Match the INC2 last deliberate RDRAM reference. */
    xori    $a0,$v0,RTC_COOKIE
    addiu   $t9,$a2,.Lslide-accu_rtc_cpu+20
    accu_count_phase_jump $fp
.Lslide:
    .rept 5
    nop
    .endr
    b       accu_rtc_open
     nop

    /* Count is half-rate (VR4300 User's Manual §6.3.3). Keep all live
       operands and samples in registers through the last row load. */
    .balign 32
accu_rtc_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    ori     $v0,$zero,0x00ad        /* Release, clear BROKE/SSTEP and disable BREAK IRQ. */
    nop
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
accu_rtc_owner_start:
    sw      $s4,4($s1)
    sync
    mfc0    $t4,$9
    mfc0    $t5,$9
accu_rtc_release:
    sw      $v0,16($s0)
    sync
    mfc0    $t6,$9

    addu    $s7,$s7,$t2
2:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s7
    bltz    $v0,2b
     nop
    beqz    $s5,.Lstream
     nop
    sw      $s5,0($s1)
    sync
    mfc0    $t7,$9
accu_rtc_follower:
    sw      $s6,4($s1)
    sync
    b       .Lcpu
     mfc0   $t8,$9

.Lstream:
    /* The two incremental ENDs publish contiguous parcels. The prefix
       runs the same clock gates with the stores suppressed. */
    addiu   $v1,$s4,1152
    mfc0    $t7,$9
    beqz    $s6,3f
     nop
accu_rtc_extend:
    sw      $v1,4($s1)
    sync
3:  mfc0    $t8,$9
    addiu   $s7,$s7,64
4:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s7
    bltz    $v0,4b
     nop
    mfc0    $t9,$9
    beqz    $s6,5f
     nop
    sw      $s6,4($s1)
    sync
5:  mfc0    $s3,$9
    beqz    $s6,6f
     move   $s2,$zero
    b       .Lwait_marker
     nop
6:  b       .Lwait_marker
     move   $s6,$s4

.Lcpu:
    addu    $s3,$s3,$t2
7:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s3
    bltz    $v0,7b
     nop
    move    $v0,$zero
    mfc0    $t9,$9
accu_rtc_demand:
    lw      $v0,0($s2)              /* Same-slot NOP for the donor. */
    xori    $s2,$v0,RTC_COOKIE
    mfc0    $s3,$9

.Lwait_marker:
    /* Cause identifies the RSP sample without a CPU MMIO or data read
       in the observation loop. DP and SP retirement follow separately. */
    move    $k0,$zero
    move    $k1,$zero
    move    $a3,$zero
8:  mfc0    $v0,$9
    mfc0    $v1,$13
    andi    $v1,$v1,0x400
    bnez    $v1,9f
     subu   $a2,$v0,$t2
    sltiu   $v1,$a2,4096
    move    $k0,$v0
    bnez    $v1,8b
     ori    $a3,$a3,2
    b       10f
     nop
9:  mfc0    $k1,$9
    ori     $a3,$a3,1
10:
    move    $s4,$t6                 /* Left-censored lower endpoints. */
    move    $s7,$t8
    move    $s5,$zero
    move    $fp,$zero
11:
    bnez    $s5,13f
     nop
    mfc0    $v0,$9
    lw      $v1,16($s0)
    andi    $v1,$v1,0xc
    bnez    $v1,12f
     nop
    b       13f
     mfc0   $s5,$9
12:
    move    $s4,$v0
13:
    bnez    $fp,16f
     nop
    mfc0    $v0,$9
    lw      $v1,8($s1)
    bne     $v1,$s6,15f
     nop
    lw      $v1,12($s1)
    andi    $v1,$v1,0x740
    bnez    $v1,15f
     nop
    b       16f
     mfc0   $fp,$9
15: move    $s7,$v0
16: and     $v1,$zero,$zero
    beqz    $s5,17f
     nop
    bnez    $fp,18f
     nop
17: mfc0    $v0,$9
    subu    $v0,$v0,$t2
    sltiu   $v1,$v0,8192
    bnez    $v1,11b
     nop
18:
    mfc0    $s6,$9
accu_rtc_probe:
    lw      $v1,0($ra)
    xori    $v1,$v1,RTC_COOKIE
    mfc0    $a2,$9
    sw      $t0,0($a1)
    sw      $t1,4($a1)
    sw      $t2,8($a1)
    sw      $t3,12($a1)
    sw      $t4,16($a1)
    sw      $t5,20($a1)
    sw      $t6,24($a1)
    sw      $t7,28($a1)
    sw      $t8,32($a1)
    sw      $t9,36($a1)
    sw      $s3,40($a1)
    sw      $s2,44($a1)
    sw      $k0,48($a1)
    sw      $k1,52($a1)
    sw      $a3,56($a1)
    sw      $s4,60($a1)
    sw      $s5,64($a1)
    sw      $s7,68($a1)
    sw      $fp,72($a1)
    sw      $s6,76($a1)
    sw      $a2,80($a1)
    sw      $v1,84($a1)
    sw      $a0,88($a1)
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
     addiu  $sp,$sp,80
    .balign 32
accu_rtc_cpu_end:

    /* Use the INC2 RSP template. Its offer and local tap PCs are retained
       when the guest installs the explicit INC2 delay and observer slots. */
#define accu_first_rsp accu_rtc_rsp
#define accu_first_rsp_after accu_rtc_rsp_after
#define accu_first_rsp_before accu_rtc_rsp_before
#define accu_first_rsp_drain accu_rtc_rsp_drain
#define accu_first_rsp_end accu_rtc_rsp_end
#define accu_first_rsp_marker accu_rtc_rsp_marker
#define accu_first_rsp_offer accu_rtc_rsp_offer
#define accu_first_rsp_read accu_rtc_rsp_read
#include "rdram_first_grant_rsp.inc"
    .set pop
