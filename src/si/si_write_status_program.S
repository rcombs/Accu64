#include "si_write_status_layout.h"
#include "si_posted_read.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.16.si_write_status,"a",@progbits
    .balign 32
    .globl sws_image

    .macro sws_warm bytes
    li      $t0,SWS_CODE
    addiu   $t1,$t0,\bytes
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    .endm

    .macro sws_sample value,stamp
    lw      \value,24($a3)
    or      \value,\value,$zero
    mfc0    \stamp,$9
    .endm

/* a0: trace, a1: opening age, a2: WR64B or no-store sham, a3: Count gate.
   Use the SOW1 dependent PIF word as serial phase reference. Time
   through each dependent use (VR4300 UM §6.3.3). Keep everything
   in registers through the last cut, with no MI reads in the train. */
sws_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    /* Only this half of the image is live after the BANK anchor. */
    sws_warm SWS_DIRECT_ENTRY
    mfc0    $t8,$9
.Lrefresh_gate:
    mfc0    $t0,$9
    subu    $t0,$t0,$a3
    bltz    $t0,.Lrefresh_gate
     nop
    lui     $a3,0xa480
    li      $t0,0xbfc007c0
    li      $t7,0x1fc007c0
    mfc0    $t9,$9
    lw      $t0,4($t0)
    or      $t0,$t0,$zero
    mfc0    $v0,$9
.Lgate:
    mfc0    $t0,$9
    subu    $t0,$t0,$v0
    sltu    $t0,$t0,$a1
    bnez    $t0,.Lgate
     nop
    beqz    $a2,.Lfirst
     mfc0   $v1,$9
    sw      $t7,16($a3)
.Lfirst:
    sync
    mfc0    $t7,$9
    mfc0    $s0,$9
    sws_sample $t0,$s1
    sws_sample $t1,$s2
    sws_sample $t2,$s3
    sws_sample $t3,$s4
    sws_sample $t4,$s5
    sws_sample $t5,$s6
    sws_sample $t6,$s7

    sw      $v0,SWS_REFERENCE($a0)
    sw      $v1,SWS_OFFER($a0)
    sw      $t7,SWS_OFFER+4($a0)
    sw      $s0,SWS_STAMPS($a0)
    sw      $s1,SWS_STAMPS+4($a0)
    sw      $s2,SWS_STAMPS+8($a0)
    sw      $s3,SWS_STAMPS+12($a0)
    sw      $s4,SWS_STAMPS+16($a0)
    sw      $s5,SWS_STAMPS+20($a0)
    sw      $s6,SWS_STAMPS+24($a0)
    sw      $s7,SWS_STAMPS+28($a0)
    sw      $t0,SWS_STATUS($a0)
    sw      $t1,SWS_STATUS+4($a0)
    sw      $t2,SWS_STATUS+8($a0)
    sw      $t3,SWS_STATUS+12($a0)
    sw      $t4,SWS_STATUS+16($a0)
    sw      $t5,SWS_STATUS+20($a0)
    sw      $t6,SWS_STATUS+24($a0)
    sw      $t8,SWS_READY($a0)
    sw      $t9,SWS_GUARD_OPEN($a0)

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

    .org sws_image+SWS_DIRECT_ENTRY
/* a0: trace, a1: optional second PIF word, a2: requested gap.
   The first SI_STATUS load always follows the first SW. The second
   leaves no intervening peripheral traffic before its issue stamp. */
    sws_warm SWS_CODE_BYTES
    lui     $a3,0xa480
    li      $t9,0xbfc007c0
    li      $t8,SI_POSTED_TAG
    li      $v1,~SI_POSTED_GUARD
    move    $t4,$zero
    move    $t5,$zero
    mfc0    $t0,$9
    sw      $t8,0($t9)
    mfc0    $t1,$9
    lw      $t2,24($a3)
    beqz    $a1,.Ldirect_late
     mfc0   $t3,$9
    beqz    $a2,.Ldirect_second
     nop
.Ldirect_gate:
    mfc0    $t4,$9
    subu    $t4,$t4,$t0
    sltu    $t4,$t4,$a2
    bnez    $t4,.Ldirect_gate
     nop
.Ldirect_second:
    mfc0    $t4,$9
    sw      $v1,0($a1)
    mfc0    $t5,$9
.Ldirect_late:
    lw      $t6,24($a3)
    or      $t6,$t6,$zero
    mfc0    $t7,$9
    lui     $v0,0xa430
    lw      $t8,8($v0)
    sw      $t0,SWS_DIRECT_FIRST($a0)
    sw      $t1,SWS_DIRECT_FIRST+4($a0)
    sw      $t3,SWS_DIRECT_FIRST+8($a0)
    sw      $t2,SWS_DIRECT_EARLY($a0)
    sw      $t4,SWS_DIRECT_SECOND($a0)
    sw      $t5,SWS_DIRECT_SECOND+4($a0)
    sw      $t7,SWS_DIRECT_SECOND+8($a0)
    sw      $t6,SWS_DIRECT_LATE($a0)
    jr      $ra
     sw     $t8,SWS_DIRECT_MI($a0)
    .org sws_image+SWS_CODE_BYTES
    .set pop
