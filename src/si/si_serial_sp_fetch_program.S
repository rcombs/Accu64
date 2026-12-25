#include "si_serial_refill.h"
#include "si_serial_sp_fetch.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_serial_sp_fetch_image,"a",@progbits
    .balign 32
    .globl sfe_image, sfe_image_end, sfe_offer_slot
    .globl sfe_long_body, sfe_body_return, sfe_poll_body

/* Fill the whole caller and cached control body. Finish the setup
 * loads and stack accesses before waiting for the rising RI BANK edge. */
sfe_image:
    daddiu  $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    andi    $a3,$a1,7
    lw      $a2,SFE_BODY_PC($a0)
    lw      $s1,SFE_ORIGIN($a0)
    lw      $s6,SFE_PAYLOAD($a0)
    lui     $s2,0xa480
    li      $t0,SSF_CODE
    addiu   $t1,$t0,SSF_OVERLAP_CODE_BYTES
.Lwarm_fetch:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_fetch
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lexit_fetch
     move   $s0,$t7
    move    $s3,$v0
    lw      $s4,16($t9)
    li      $t8,0xbfc007c0
.Lwait_fetch:
    mfc0    $t0,$9
    subu    $t0,$t0,$s0
    sltiu   $t0,$t0,192
    bnez    $t0,.Lwait_fetch
     nop

    mfc0    $s5,$9
sfe_offer_slot:
    sw      $s6,0($t8)
    .rept 64
    nop
    .endr
    sync
    mfc0    $s6,$9
    mfc0    $t0,$9
    lw      $t1,24($s2)
    mfc0    $t2,$9
    li      $v0,SFE_SEED
    li      $t9,SSF_CODE
    addiu   $t9,$t9,.Lrunway_fetch-sfe_image+20
    accu_count_phase_jump $s1
.Lrunway_fetch:
    .rept 5
    nop
    .endr
    b       .Lopen_fetch
     nop

.Lopen_fetch:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $a2
     nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    mfc0    $t7,$9
    lw      $t8,24($s2)
    mfc0    $t9,$9

    /* Completion is outside the fetch bracket. Observe it before
       spilling the fixed-aperture samples to uncached RDRAM. */
    lui     $a3,0xa470
    lw      $s2,16($a3)
    andi    $a1,$a1,0x100
    beqz    $a1,.Lsave_fetch
     move   $a1,$t7
    lui     $a3,0xa430
.Lcompletion_fetch:
    lui     $at,0xa480
    mfc0    $a2,$9
    lw      $s1,24($at)
    lw      $v1,8($a3)
    andi    $at,$s1,3
    bnez    $at,.Lpending_fetch
     andi   $at,$v1,2
    bnez    $at,.Lcompleted_fetch
     nop
.Lpending_fetch:
    move    $a1,$a2
    subu    $at,$a2,$t7
    sltiu   $at,$at,4096
    bnez    $at,.Lcompletion_fetch
     nop
.Lcompleted_fetch:
    mfc0    $at,$9
    sw      $a1,SFE_COMPLETION($a0)
    sw      $at,SFE_COMPLETION+4($a0)
    sw      $s1,SFE_COMPLETION+8($a0)
    sw      $v1,SFE_COMPLETION+12($a0)
.Lsave_fetch:
    sw      $s3,SFE_EDGE($a0)
    sw      $s0,SFE_EDGE+4($a0)
    sw      $s4,SFE_RI($a0)
    sw      $s2,SFE_RI+4($a0)
    sw      $s5,SFE_OFFER($a0)
    sw      $s6,SFE_OFFER+4($a0)
    sw      $t0,SFE_PRE($a0)
    sw      $t1,SFE_PRE+4($a0)
    sw      $t2,SFE_PRE+8($a0)
    sw      $k0,SFE_STAMPS($a0)
    sw      $k1,SFE_STAMPS+4($a0)
    sw      $t3,SFE_STAMPS+8($a0)
    sw      $t4,SFE_STAMPS+12($a0)
    sw      $t5,SFE_STAMPS+16($a0)
    sw      $t6,SFE_STAMPS+20($a0)
    sw      $t7,SFE_POST($a0)
    sw      $t8,SFE_POST+4($a0)
    sw      $t9,SFE_POST+8($a0)
    sw      $v0,SFE_RETURN($a0)
    sync
.Lexit_fetch:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     daddiu $sp,$sp,64
sfe_image_end:

/* Replace the ninth and tenth words with this return pair for the
 * short body. Both lengths enter at the same address. */
sfe_long_body:
    .rept SFE_LONG
    addiu   $v0,$v0,1
    .endr
sfe_body_return:
    jr      $ra
     xori   $v0,$v0,0xa7

/* Four dependent SI_STATUS reads in the same eight issue slots as
 * the short integer body. OR retains the raw bits seen by the train. */
sfe_poll_body:
    .rept 4
    lw      $v1,24($s2)
    or      $v0,$v0,$v1
    .endr
    .set pop
