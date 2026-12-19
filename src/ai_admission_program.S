#include "ai_admission_layout.h"

    .set noreorder
    .section .rodata.accu64.after_scopes.final.124.ai_admission_image,"a",@progbits
    .balign 32
    .globl accu_aie_image, accu_aie_handler, accu_aie_close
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
    .org accu_aie_image + AIE_OFFER_OFFSET - 4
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
    jr      $v1
     nop

    .balign 32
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
    .org accu_aie_image + AIE_CODE_BYTES
