#include "si_read_recovery_layout.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.147.si_read_recovery_train,"a",@progbits
    .balign 32
    .globl sir_train_image,sir_train_load,sir_train_end

    .macro sir_train_lane stamps, words, pack, next
    move    \stamps,$v0
    .if \pack
    dsll32  \words,$t6,0
    .else
    or      \words,\words,$t6
    .endif
    b       \next
     addiu  $a1,$a1,16
    .endm

    .macro sir_train_bus offset
    lui     $t0,0xa480
    lw      $t1,24($t0)
    lui     $t0,0xa430
    lw      $t2,8($t0)
    lui     $t0,0xa470
    lw      $t3,16($t0)
    sw      $t1,\offset($a0)
    sw      $t2,\offset+4($a0)
    sw      $t3,\offset+8($a0)
    .endm

sir_train_image:
    b       .Lsetup
     nop

    /* Use the padding before the fixed sampler for matrix scheduling.
       Count triplets resolve two CPU clocks per Count (VR4300 UM §6.3.3).
       Doubling the Count and adding its half lets the subtraction below
       work modulo a word, including across Count rollover. */
.Lmiddle_ref:
    sltiu   $t0,$a2,2*SIR_MIDDLE_OMIT_MIN
    beqz    $t0,.Lomit_middle
     move   $v0,$a2
    addiu   $t0,$s5,-SIR_FIXED_MODE
    bnez    $t0,.Lgate_next
     sll    $s4,$t3,1
    subu    $t0,$t4,$t3
    addu    $s4,$s4,$t0
    b       .Lgate_next
     addiu  $s4,$s4,2*SIR_FIXED_OFFSET
.Lomit_middle:
    move    $fp,$zero
    b       .Lgate_next
     addiu  $a1,$a1,16

.Lmiddle_close:
    addiu   $t0,$s5,-SIR_FIXED_MODE
    bnez    $t0,.Lnext
     sll    $t0,$t3,1
    subu    $t1,$t4,$t3
    addu    $t0,$t0,$t1
    /* Remaining clocks to reference + 32 periods + the short gap. */
    subu    $v0,$s4,$t0
    b       .Lgate_next
     addu   $v0,$v0,$a2

    /* Use the remaining padding for the alternate-gap dispatch. */
.Lalternate:
    b       .Lgate_next
     move   $v0,$at

    /* The final-word LW occupies the same scratch PC as SIR1's
       target. Every visit uses this instruction and its dependent OR.
       VR4300 UM §12.5.4 describes the external uncached read request. */
    .org sir_train_image+SIL_TARGET_OFF+4-28
.Lopen:
    si_count_taps $t0,$t1,$t2
sir_train_load:
    lw      $t6,0x7fc($ra)
    or      $t6,$t6,$zero
    si_count_taps $t3,$t4,$t5

    /* VR4300 UM §6.3.3. Save the measured Count deltas, including the
       two short offsets in each triplet, without a memory access.
       A wide short offset sets bit 63. C checks the whole train span
       before decoding the two 20-bit offsets from the saved epoch. */
    subu    $t1,$t1,$t0
    subu    $t2,$t2,$t0
    subu    $v1,$t4,$t3
    subu    $t5,$t5,$t3
    or      $t7,$t1,$t2
    or      $t7,$t7,$v1
    or      $t7,$t7,$t5
    srl     $t7,$t7,4
    sltu    $t7,$zero,$t7
    dsll32  $t7,$t7,31
    dsll    $t2,$t2,4
    dsll    $v1,$v1,8
    dsll    $t5,$t5,12
    or      $t7,$t7,$t1
    or      $t7,$t7,$t2
    or      $t7,$t7,$v1
    or      $t7,$t7,$t5
    subu    $v0,$t0,$t9
    subu    $t8,$t3,$t9
    dsll32  $v0,$v0,4
    dsll    $t8,$t8,16
    or      $v0,$v0,$t8
    or      $v0,$v0,$t7
    dsll32  $t6,$t6,0
    jr      $a1
     dsrl32 $t6,$t6,0

.Llanes:
    sir_train_lane $s0,$gp,1,.Llead
    sir_train_lane $s1,$gp,0,.Lnext
    sir_train_lane $s2,$fp,1,.Lalternate
    sir_train_lane $s3,$fp,0,.Lnext
    sir_train_lane $s4,$k0,1,.Lalternate
    sir_train_lane $s5,$k0,0,.Lnext
    sir_train_lane $s6,$k1,1,.Lalternate
    sir_train_lane $s7,$k1,0,.Lpublish

.Llead:
    b       .Lgate_next
     move   $v0,$a3
.Lnext:
    move    $v0,$a2
.Lgate_next:
    /* Add the requested CPU clocks to the first tap of the actual
       reply, carrying its half-clock into the target Count. */
    subu    $v1,$t4,$t3
    addiu   $v1,$v1,-1
    addu    $v0,$v0,$v1
    andi    $v1,$v0,1
    srl     $v0,$v0,1
    addu    $v0,$v0,$t3
    /* The gate returns four Count before the measured opening, then
       the branch and opening triplet consume those eight clocks. */
    bal     .Lgate
     addiu  $v0,$v0,-4
    b       .Lopen
     lui    $ra,0xbfc0

.Lgate:
    si_gate_count .Lpublish

.Lsetup:
    daddiu  $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $gp,64($sp)
    sd      $fp,72($sp)
    sd      $ra,80($sp)
    li      $t0,SIL_RUNNER
    addiu   $t1,$t0,sir_train_end-sir_train_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sir_train_bus SIR_TRAIN_BEFORE
    move    $s5,$a3
    move    $a3,$a2
    move    $a2,$a1
    /* The fourth argument is zero for equal gaps, one for the
       middle-read controls, two for a fixed target, or the alternate gap. */
    li      $a1,SIL_RUNNER
    addiu   $a1,$a1,.Llanes-sir_train_image
    beqz    $s5,.Lbegin
     move   $at,$a2
    sltiu   $v0,$s5,SIR_FIXED_MODE+1
    beqz    $v0,.Lbegin
     move   $at,$s5
    addiu   $a1,$a1,.Lmiddle_lanes-.Llanes
.Lbegin:
    ori     $t2,$zero,SIR_QUIET_COUNT
    mfc0    $t9,$9
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t9
    sltu    $t0,$t0,$t2
    bnez    $t0,.Lquiet
     nop
    b       .Lopen
     lui    $ra,0xbfc0

.Lpublish:
    mfc0    $t8,$9
    sw      $t9,SIR_TRAIN_EPOCH($a0)
    sw      $t8,SIR_TRAIN_END($a0)
    sd      $s0,SIR_TRAIN_TIMES+0($a0)
    sd      $s1,SIR_TRAIN_TIMES+8($a0)
    sd      $s2,SIR_TRAIN_TIMES+16($a0)
    sd      $s3,SIR_TRAIN_TIMES+24($a0)
    sd      $s4,SIR_TRAIN_TIMES+32($a0)
    sd      $s5,SIR_TRAIN_TIMES+40($a0)
    sd      $s6,SIR_TRAIN_TIMES+48($a0)
    sd      $s7,SIR_TRAIN_TIMES+56($a0)
    sd      $gp,SIR_TRAIN_VALUES+0($a0)
    sd      $fp,SIR_TRAIN_VALUES+8($a0)
    sd      $k0,SIR_TRAIN_VALUES+16($a0)
    sd      $k1,SIR_TRAIN_VALUES+24($a0)
    sir_train_bus SIR_TRAIN_AFTER
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $gp,64($sp)
    ld      $fp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     daddiu $sp,$sp,96

    /* The omitted arm skips lane 2. All targets pass through lane 3
       and the same sampler PC. No memory or MMIO is added to the gap. */
.Lmiddle_lanes:
    sir_train_lane $s0,$gp,1,.Llead
    sir_train_lane $s1,$gp,0,.Lmiddle_ref
    sir_train_lane $s2,$fp,1,.Lmiddle_close
    sir_train_lane $s3,$fp,0,.Lpublish
    .org sir_train_image+SIR_CODE_BYTES
sir_train_end:
    .set pop
