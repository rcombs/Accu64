#include "si_read_recovery_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.147.si_read_recovery,"a",@progbits
    .balign 32
    .globl sir_image, sir_end, sir_prior_load, sir_target_load

    .macro sir_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro sir_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

sir_image:
    b       .Lsetup
     nop

    .org sir_image+SIL_TARGET_OFF-100
.Lopen:
    /* VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. Observe both
       ends of each uncached LW and dependent use in half Count. */
    sir_taps $t0,$t1,$t2
sir_prior_load:
    lw      $t3,0($a2)
    or      $t3,$t3,$zero
    sir_taps $t4,$t5,$t6
.Lgap:
    bnez    $a3,.Lgap
     addiu  $a3,$a3,-1
    nop
    sir_taps $t7,$t8,$t9
sir_target_load:
    lw      $v0,0($a1)
    or      $v0,$v0,$zero
    sir_taps $v1,$s4,$s5

    /* No stack, stores or MMIO between the opening and final close. */
    sir_save SIR_PRIOR_OPEN,$t0,$t1,$t2
    sir_save SIR_PRIOR_CLOSE,$t4,$t5,$t6
    sir_save SIR_TARGET_OPEN,$t7,$t8,$t9
    sir_save SIR_TARGET_CLOSE,$v1,$s4,$s5
    sw      $t3,SIR_PRIOR_VALUE($a0)
    sw      $v0,SIR_TARGET_VALUE($a0)
    lui     $t0,0xa480
    lw      $t1,24($t0)
    lui     $t0,0xa430
    lw      $t2,8($t0)
    lui     $t0,0xa470
    lw      $t3,16($t0)
    sw      $t1,SIR_POST_STATUS($a0)
    sw      $t2,SIR_POST_MI($a0)
    sw      $t3,SIR_RI_AFTER($a0)
    b       .Lrestore
     nop

.Lsetup:
    /* Complete stack writes and I-cache fills before the quiet wait.
       a3 counts two-clock loop iterations beyond the fixed scaffold. */
    daddiu  $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    li      $t0,SIL_RUNNER
    addiu   $t1,$t0,sir_end-sir_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    lui     $t0,0xa470
    lw      $s3,16($t0)
    lui     $t0,0xa430
    lw      $s1,8($t0)
    lui     $t0,0xa480
    lw      $s0,24($t0)
    mfc0    $s2,$9
    andi    $t0,$s0,0x1003
    andi    $t1,$s1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lrestore
     ori    $t2,$zero,SIR_QUIET_COUNT
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t1,$t0,$t2
    bnez    $t1,.Lquiet
     nop
    b       .Lopen
     nop

.Lrestore:
    sw      $s0,SIR_PRE_STATUS($a0)
    sw      $s1,SIR_PRE_MI($a0)
    sw      $s2,SIR_QUIET($a0)
    sw      $s3,SIR_RI_BEFORE($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     daddiu $sp,$sp,48
    .balign 32
sir_end:
    .set pop
