#include "pi/pi_sp_buffer_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "sp/sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_sp_buffer_images,"a",@progbits
    .balign 32
    .globl psb_image, psb_end, psb_pi_offer, psb_sp_release, psb_tap

    .macro psb_stamp first=$t0,middle=$t1,last=$t2
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    .rept 4
    nop
    .endr
    mfc0    \last,$9
    .endm

    .macro psb_save offset
    sw      $t0,\offset($a0)
    sw      $t1,\offset+4($a0)
    sw      $t2,\offset+8($a0)
    .endm

    .macro psb_wait deadline
.Lwait\@:
    mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,.Lwait\@
     nop
    .endm

    .macro psb_gate
    li      $t9,PSB_CODE
    addiu   $t9,$t9,.Lgate\@-psb_image
    move    $a3,$s3
    accu_count_phase_jump $at
    .rept 5
    nop
    .endr
.Lgate\@:
    b       .Lstamp\@
     nop
.Lstamp\@:
    psb_stamp
    nop
    .endm

psb_image:
    sd      $s0,PSB_SAVE($a0)
    sd      $s1,PSB_SAVE+8($a0)
    sd      $s2,PSB_SAVE+16($a0)
    sd      $s3,PSB_SAVE+24($a0)
    sd      $s4,PSB_SAVE+32($a0)
    sd      $s5,PSB_SAVE+40($a0)
    sd      $s6,PSB_SAVE+48($a0)
    sd      $s7,PSB_SAVE+56($a0)

    li      $t0,PSB_CODE
    addiu   $t1,$t0,psb_end-psb_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* Pin the trace lines before the BANK bracket. Later trace stores
       hit exclusively in this fixed live record. No timed stack use. */
    move    $t0,$a0
    addiu   $t1,$a0,PSB_SAVE+64
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop

    lw      $at,PSB_ORIGIN($a0)
    lw      $s3,PSB_PHASE($a0)
    lw      $s4,PSB_SP_AGE($a0)
    lw      $s5,PSB_TAP_AGE($a0)
    lw      $s6,PSB_ADDRESS($a0)
    lw      $s7,PSB_PRIME($a0)
    lw      $a2,PSB_LENGTH($a0)
    sync
    sru_refresh_poll
    beqz    $v1,.Lbad
     sw     $v0,PSB_BANK($a0)
    sw      $t7,PSB_BANK+4($a0)
    addiu   $s1,$t7,PSB_LEAD
    lw      $v0,16($t9)
    sw      $v0,PSB_BANK+8($a0)
    addiu   $t7,$s1,-80
    psb_wait $t7
    mfc0    $t0,$9
    lw      $t1,0($s7)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    psb_save PSB_PRIMED

    lui     $s0,0xa460
    psb_wait $s1
    psb_gate
psb_pi_offer:
    sw      $a2,12($s0)         /* Same PC and timing slot in the no-PI sham. */
    mfc0    $v0,$9
    psb_save PSB_PI_OPEN
    sw      $v0,PSB_PI_CLOSE($a0)
    move    $s2,$t0
    sltu    $a1,$s5,$s4         /* The late ordered control taps before SP release. */
    bnez    $s5,.Ltap_order
     nop
    move    $a1,$zero           /* The Cause-only path has no CPU tap. */
.Ltap_order:
    addu    $s4,$s4,$s2
    addu    $s5,$s5,$s2
    bnez    $a1,.Ltap
     nop
.Lrelease:
    lui     $s0,0xa404
    ori     $a2,$zero,1
    psb_wait $s4
    psb_gate
psb_sp_release:
    sw      $a2,16($s0)         /* Short RSP read, donor, or no-release sham. */
    mfc0    $v0,$9
    psb_save PSB_SP_OPEN
    sw      $v0,PSB_SP_CLOSE($a0)

    bnez    $a1,.Lpoll
     ori    $t7,$zero,1
    beq     $s6,$t7,.Lpoll
     nop
.Ltap:
    psb_wait $s5
    psb_gate
    move    $v1,$zero
psb_tap:
    lw      $v1,0($s6)          /* Exactly one data or register sample. */
    or      $v1,$v1,$zero
    psb_stamp $t3,$t4,$t5
    psb_save PSB_TAP_OPEN
    sw      $t3,PSB_TAP_CLOSE($a0)
    sw      $t4,PSB_TAP_CLOSE+4($a0)
    sw      $t5,PSB_TAP_CLOSE+8($a0)
    bnez    $a1,.Lrelease
     sw     $v1,PSB_VALUE($a0)

    /* PI-only IP2 mask during the inbound visits and SP-only mask in
       the SP controls. If the first read is high, leave the low bound
       open. Only Count and Cause are read between these polls. */
.Lpoll:
    move    $t6,$zero
    addiu   $s1,$s2,4000
3:  mfc0    $t7,$9
    mfc0    $a2,$13
    nop
    mfc0    $t8,$9
    andi    $v0,$a2,0x400
    bnez    $v0,4f
     subu   $v0,$t8,$s1
    bltz    $v0,3b
     move   $t6,$t7
    b       .Lbad
     nop
4:  sw      $t6,PSB_IRQ($a0)
    sw      $t8,PSB_IRQ+4($a0)
    sw      $a2,PSB_CAUSE($a0)
    b       .Lreturn
     move   $v0,$zero
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,PSB_SAVE($a0)
    ld      $s1,PSB_SAVE+8($a0)
    ld      $s2,PSB_SAVE+16($a0)
    ld      $s3,PSB_SAVE+24($a0)
    ld      $s4,PSB_SAVE+32($a0)
    ld      $s5,PSB_SAVE+40($a0)
    ld      $s6,PSB_SAVE+48($a0)
    ld      $s7,PSB_SAVE+56($a0)
    jr      $ra
     nop
    .balign 32
psb_end:

#define PARCEL_RSP_START psb_rsp
#define PARCEL_RSP_END psb_rsp_end
#define PARCEL_RSP_LENGTH psb_rsp_length
#define PARCEL_RSP_OFFER psb_rsp_offer
#define PARCEL_RSP_BREAK psb_rsp_break
#define PARCEL_RSP_PRE_MARKER psb_rsp_pre_marker
#include "sp/sp_parcel_worker.inc"
    .set pop
