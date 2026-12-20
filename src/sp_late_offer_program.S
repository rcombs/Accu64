#include "sp_late_offer_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_late_offer_image,"a",@progbits
    .balign 32
    .globl accu_slo_cpu, accu_slo_cpu_end
    .globl accu_slo_lead, accu_slo_tag, accu_slo_sync, accu_slo_read
accu_slo_cpu:
    /* a0: observation, a1: KSEG1 row, a2: desired RI BANK bit,
       a3: installed image. The stack is untouched in the timed window. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    addiu   $t0,$a3,SLO_IMAGE_BYTES
1:  cache   0x14,0($a3)
    addiu   $a3,$a3,32
    bne     $a3,$t0,1b
     nop
    sync
    lui     $s0,0xa470
    lui     $s1,0xa404
    lui     $s2,1
    li      $s3,SLO_LEAD_VALUE
    li      $s4,SLO_NEW
    lw      $t0,0x10($s0)
    mfc0    $t1,$9
    and     $t2,$t0,$s2
    move    $t3,$t1
.Ledge:
    mfc0    $t4,$9
    lw      $t5,0x10($s0)
    mfc0    $t6,$9
    and     $t7,$t5,$s2
    beq     $t7,$t2,.Lnext
     nop
    beq     $t7,$a2,.Ledge_found
     nop
.Lnext:
    move    $t2,$t7
    move    $t0,$t5
    subu    $t8,$t6,$t1
    sltiu   $t8,$t8,SLO_REFRESH_LIMIT
    bnez    $t8,.Ledge
     move   $t3,$t4
    b       .Lreturn
     nop
.Ledge_found:
    sw      $t3,SLO_T_EDGE($a0)
    sw      $t6,SLO_T_EDGE+4($a0)
    sw      $t0,SLO_T_RI($a0)
    sw      $t5,SLO_T_RI+4($a0)
    sync
    addiu   $s5,$t6,SLO_SETTLE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s5
    bltz    $t0,1b
     nop
    lw      $s2,SLO_PRIMER($a1)
    or      $s2,$s2,$zero
    mfc0    $s0,$9

    ori     $t2,$zero,1          /* SP_WSTATUS_CLEAR_HALT */
    mfc0    $s5,$9
    sw      $t2,16($s1)
    sync
    mfc0    $s6,$9
    addiu   $s7,$s6,SLO_CPU_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s7
    bltz    $t0,1b
     nop
    /* CPU-local taps keep the race free of SP, RI and VI reads. */
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    nop
    .globl accu_slo_lead
accu_slo_lead:
    sw      $s3,SLO_LEAD0($a1)
    sw      $s3,SLO_LEAD1($a1)
    sw      $s3,SLO_LEAD2($a1)
    /* VR4300 User's Manual §4.9. The adjacent Count stamps bound
       CPU issue/acceptance before buffered external write service. */
    mfc0    $t3,$9
    .globl accu_slo_tag
accu_slo_tag:
    sw      $s4,SLO_TAG($a1)
    mfc0    $t4,$9
    mfc0    $t5,$9
    .globl accu_slo_sync
accu_slo_sync:
    sync
    mfc0    $t6,$9
    mfc0    $a3,$9
    move    $v1,$zero
accu_slo_read:
    lw      $v1,SLO_CONTROL($a1)
    or      $v1,$v1,$zero
    mfc0    $a1,$9

    andi    $t7,$t1,0x400
    bnez    $t7,.Learly
     move   $t8,$t0
    addiu   $s7,$s6,SLO_WINDOW
.Lpoll:
    mfc0    $t7,$9
    mfc0    $v0,$13
    mfc0    $t9,$9
    andi    $a2,$v0,0x400
    bnez    $a2,.Lwait
     subu   $a2,$t9,$s7
    bltz    $a2,.Lpoll
     move   $t8,$t7
    move    $t9,$zero
    b       .Lexport
     move   $v0,$zero
.Learly:
    move    $t8,$s5
    move    $t9,$t2
    move    $v0,$t1
.Lwait:
    addiu   $s7,$s6,SLO_WINDOW
1:  mfc0    $t7,$9
    subu    $t7,$t7,$s7
    bltz    $t7,1b
     nop
.Lexport:
    sw      $s0,SLO_T_PRIME($a0)
    sw      $s2,SLO_T_PRIME+4($a0)
    sw      $s5,SLO_T_RELEASE($a0)
    sw      $s6,SLO_T_RELEASE+4($a0)
    sw      $t3,SLO_T_ISSUE($a0)
    sw      $t4,SLO_T_ISSUE+4($a0)
    sw      $t5,SLO_T_DRAIN($a0)
    sw      $t6,SLO_T_DRAIN+4($a0)
    sw      $t0,SLO_T_EARLY($a0)
    sw      $t1,SLO_T_EARLY+4($a0)
    sw      $t2,SLO_T_EARLY+8($a0)
    sw      $t8,SLO_T_INTERRUPT($a0)
    sw      $t9,SLO_T_INTERRUPT+4($a0)
    sw      $v0,SLO_T_INTERRUPT+8($a0)
    sw      $a3,SLO_T_ORDERED($a0)
    sw      $a1,SLO_T_ORDERED+4($a0)
    sw      $v1,SLO_T_ORDERED+8($a0)
    ori     $t0,$zero,1
    sw      $t0,SLO_T_READY($a0)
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
    .org accu_slo_cpu+SLO_IMAGE_BYTES
accu_slo_cpu_end:

    .balign 16
    .globl accu_slo_rsp, accu_slo_rsp_end, accu_slo_rsp_branch
    .globl accu_slo_rsp_pre, accu_slo_rsp_offer, accu_slo_rsp_post
    .globl accu_slo_rsp_retire, accu_slo_rsp_break, accu_slo_rsp_marker
accu_slo_rsp:
    lw      $1,0($zero)
    ori     $2,$zero,SLO_LOCAL
    ori     $3,$zero,7
    ori     $4,$zero,0x10       /* SP_WSTATUS_SET_INTR */
    mtc0    $2,$0
    mtc0    $1,$1
accu_slo_rsp_branch:
    b       accu_slo_rsp_pre
     nop
    .rept SLO_MAX_PAD
    nop
    .endr
accu_slo_rsp_pre:
    nop
    /* Keep the leading marker separate from RD_LEN by eight RSP
       slots. The IRQ observation does not timestamp RDRAM service. */
    .rept 7
    nop
    .endr
accu_slo_rsp_offer:
    mtc0    $3,$2
accu_slo_rsp_post:
    nop
    .rept 4
    nop
    .endr
1:  mfc0    $5,$6
    bnez    $5,1b
     nop
accu_slo_rsp_retire:
    nop
accu_slo_rsp_break:
    break   0
accu_slo_rsp_end:
accu_slo_rsp_marker:
    mtc0    $4,$4
    .set pop
