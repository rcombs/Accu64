#include "ai_admission_layout.h"

    .set noreorder
    .section .rodata.accu64.after_scopes.final.124.ai_admission_image,"a",@progbits
    .balign 32
    .globl accu_aie_image, accu_aie_handler, accu_aie_close, accu_aie_return, accu_aie_setup_patch
accu_aie_image:
    /* a0 is the fixed cached record, a1 the length, a2 the trial
       Status, and a3 Status with CPU delivery disabled. */
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_aie_image-1b
    addiu   $t9,$ra,.Lresume-1b
    addiu   $t1,$t0,AIE_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lui     $t0,0x8000
    cache   0x14,0x180($t0)
    sync
    lw      $t0,0($a0)
    lw      $t0,16($a0)
    lw      $t0,32($a0)
    lw      $t0,48($a0)
    lui     $t8,0xa450
    addiu   $t5,$zero,-1
    move    $t7,$zero
    mtc0    $a2,$12
    nop
    nop
    nop
    .org accu_aie_image + AIE_OFFER_OFFSET - 12
accu_aie_setup_patch:
    nop
    nop
.Laie_pre:
    mfc0    $t4,$9
    sw      $a1,4($t8)
    /* The installer slides this one MFC0 inside the same cached line. */
    mfc0    $t5,$9
    .rept AIE_RUNWAY_SLOTS
    nop
    .endr
accu_aie_close:
    mfc0    $t6,$9
    mtc0    $a3,$12
    nop
    nop
    nop
    sw      $t4,AIE_PRE_COUNT($a0)
    sw      $t5,AIE_POST_COUNT($a0)
    sw      $t6,AIE_RUNWAY_CLOSE($a0)
    sw      $t7,AIE_RESUME_COUNT($a0)
accu_aie_return:
    jr      $v1
     nop

    /* AIP1 also owns the return padding before the shared handler. */
    .org accu_aie_return + 20
accu_aie_handler:
    /* The vector delay slot sampled Count into k1. EPC and Cause
       describe the restart PC and branch delay state (VR4300 UM
       §6.4.18). Preserve the foreground timestamps t4 through t7. */
    mfc0    $k0,$13
    andi    $k0,$k0,0x7c
    bnez    $k0,.Lfault
     nop
    sw      $k1,AIE_ENTRY($a0)
    mfc0    $t0,$13
    mfc0    $k0,$14
    mfc0    $t1,$12
    sw      $t0,AIE_CAUSE($a0)
    sw      $k0,AIE_EPC($a0)
    sw      $t1,AIE_STATUS($a0)
    sw      $t5,AIE_SAVED_COUNT($a0)
    lui     $t2,0xa430
    mfc0    $t0,$9
    lw      $t1,8($t2)
    mfc0    $t3,$9
    sw      $t0,AIE_MI_LO($a0)
    sw      $t1,AIE_MI($a0)
    sw      $t3,AIE_MI_HI($a0)
    sw      $zero,12($t8)
    sync
    lw      $t1,8($t2)
    sw      $t1,AIE_ACKED_MI($a0)
    /* Keep delivery masked through ERET. The trampoline samples the
       first resumed instruction and then replays the original EPC. */
    mtc0    $t9,$14
    ori     $t0,$a3,2
    mtc0    $t0,$12
    nop
    nop
    nop
    mfc0    $t0,$9
    sw      $t0,AIE_BEFORE_ERET($a0)
    eret
     nop
.Lresume:
    mfc0    $t7,$9
    jr      $k0
     nop
.Lfault:
    j       inthandler
     nop

    /* Enter from the warmed worker with the original offer and vector
       still resident. Poll RI only before the CPU submits work to AI. */
    .globl accu_aie_refresh
accu_aie_refresh:
    b       .Lrefresh
     addiu  $v0,$a0,AIE_RI_OPEN
    .globl accu_aip_refresh
accu_aip_refresh:
    addiu   $v0,$a0,AIP_RI_OPEN
.Lrefresh:
    lw      $t4,0($v0)
    lui     $t3,0xa470
    lw      $t0,16($t3)
    mfc0    $t6,$9
    ori     $t7,$zero,48000
    addu    $t6,$t6,$t7
    lui     $t7,1
3:  mfc0    $t2,$9
    lw      $t1,16($t3)
    mfc0    $k1,$9
    xor     $k0,$t0,$t1
    bne     $k0,$t7,4f
     and    $k0,$t1,$t7
    bnez    $k0,5f
     move   $k0,$k1
4:  subu    $k0,$k1,$t6
    bltz    $k0,3b
     move   $t0,$t1
    move    $t2,$zero
    move    $k0,$zero
5:  sw      $t2,0($v0)
    sw      $k0,4($v0)
    addu    $t6,$k1,$t4
6:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,6b
     nop
    lui     $t3,0xa430
    move    $v0,$zero
    b       .Laie_pre
     move   $t7,$zero
    .org accu_aie_image + AIE_CODE_BYTES

    .section .rodata.accu64.after_scopes.final.128.ai_admission_ip2,"a",@progbits
    .balign 32
    .globl accu_aip_patch
accu_aip_patch:
    /* Templates installed into the AIE1 offer slots and return padding. */
    sw      $a1,12($t3)
    mfc0    $a2,$9
    mfc0    $v0,$13
    lw      $v0,8($t3)
    lw      $v0,12($t8)
    sw      $zero,12($t8)
    move    $v0,$v0
    mfc0    $t5,$9
    sw      $a2,AIP_TAP_OPEN($a0)
    sw      $v0,AIP_TAP_WORD($a0)
    jr      $v1
     nop

    .balign 32
    .globl accu_aip_ack
accu_aip_ack:
    /* The final ACK is independent of the single timed observation. Sample
       CPU pending immediately and again until clear. The first raw MI read
       follows these Cause samples (VR4300 UM §§6.4.18, 14.5). */
    addiu   $t0,$a1,AIP_ACK_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lui     $t0,0xa450
    move    $t8,$zero
    mfc0    $t1,$9
    sw      $zero,12($t0)
    mfc0    $t2,$9
    mfc0    $t3,$13
    mfc0    $t4,$9
    move    $t5,$t3
    move    $t6,$t4
    addiu   $t9,$t1,1024
2:  andi    $t7,$t5,0x400
    beqz    $t7,3f
     subu   $t7,$t6,$t9
    move    $t8,$t6
    bgez    $t7,3f
     nop
    mfc0    $t5,$13
    b       2b
     mfc0   $t6,$9
3:  sw      $t1,0($a0)
    sw      $t2,4($a0)
    sw      $t3,8($a0)
    sw      $t4,12($a0)
    sw      $t8,16($a0)
    sw      $t6,20($a0)
    jr      $ra
     sw     $t5,24($a0)
    .org accu_aip_ack + AIP_ACK_BYTES
