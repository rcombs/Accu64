#include "boot_horizontal_epoch.h"
#include "ifetch_sp_copy_layout.h"
#include "count_phase_gate.inc"
#define SCR_TAG BHE_TAG
#include "spa_register_body.inc"

    .section .rodata.boot_horizontal_epoch,"a",@progbits
    .globl bhe_runner, bhe_reference, bhe_bank, bhe_body
    .globl bhe_runner_hot, bhe_reference_hot
    .macro bhe_warm
    lui     $t0,BHE_CODE>>16
    ori     $t0,$t0,BHE_CODE&0xffff
    addiu   $t4,$t0,BHE_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t4,1b
     nop
    sync
    .endm

    .balign 32
bhe_runner:
    /* Keep the launcher warm before the Count-only wait. a0 is the
       output, a1 the final Count, a2 the target, and a3 the raw phase. */
    .macro bhe_open reference, hot
    bhe_warm
\hot:
    mfc0    $t0,$9
    subu    $t0,$a1,$t0
    slti    $t0,$t0,128
    bnez    $t0,.Lno_launch\@
     move   $t1,$ra
    addiu   $t2,$a1,-8
    addiu   $t7,$a3,4
    reduce  6
    move    $a3,$t7
    .if \reference
    ori     $a1,$zero,0x1234
    .endif
    lui     $t9,BHE_CODE>>16
    ori     $t9,$t9,((BHE_CODE & 0xffff)+(.Lwait\@-bhe_runner))
    accu_count_phase_jump
    .balign 32
    .rept 5
    nop
    .endr
.Lwait\@:
    b       .Lpoll\@
     nop
.Lpoll\@:
    mfc0    $t0,$9
    nop
    nop
    subu    $t0,$t0,$t2
    bltz    $t0,.Lpoll\@
     nop
    b       .Lopen\@
     nop
.Lno_launch\@:
    jr      $ra
     nop
.Lopen\@:
    /* VR4300 UM §6.3.3. The 3/5 and 3/3 stamp triplets recover
       both Count halves. The SP path keeps SPA1's JALR layout. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    .if \reference
    lw      $v0,0($a2)
    or      $a3,$a1,$zero
    nop
    or      $t6,$v0,$zero
    nop
    .else
    nop
    jalr    $a2
     nop
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sw      $t3,0($a0)
    sw      $t4,4($a0)
    sw      $t5,8($a0)
    sw      $t6,12($a0)
    sw      $t7,16($a0)
    sw      $t8,20($a0)
    .if !\reference
    sw      $v1,24($a0)
    sw      $t9,28($a0)
    sw      $a2,32($a0)
    sw      $a3,36($a0)
    sw      $a1,44($a0)
    .endif
    jr      $t1
     sw     $v0,40($a0)
    .endm

    bhe_open 0,bhe_runner_hot
    .balign 32
bhe_reference:
    bhe_open 1,bhe_reference_hot
    .balign 32
bhe_bank:
    bhe_warm
    sru_refresh_poll 512
    sw      $v0,0($a0)
    sw      $t7,4($a0)
    jr      $ra
     move   $v0,$v1
    .balign 32
    .globl bhe_wait
bhe_wait:
    /* Long gaps in the cold clock recorder run entirely from I-cache. */
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a0
    bltz    $t0,1b
     nop
    jr      $ra
     nop
    .org bhe_runner+BHE_CODE_BYTES
    spa_register_body bhe_body

    /* Stage 1 still owns the small DMEM calibration stack. Both local
       captures run on the same separate uncached snapshot stack. */
    .balign 8
    .globl boot_local_horizontal_on_stack
boot_local_horizontal_on_stack:
    move    $t0,$sp
    lui     $sp,BLH_STACK>>16
    ori     $sp,$sp,BLH_STACK&0xffff
    addiu   $sp,$sp,-24
    sw      $t0,16($sp)
    sw      $ra,20($sp)
    lui     $t9,%hi(boot_local_horizontal_capture)
    addiu   $t9,$t9,%lo(boot_local_horizontal_capture)
    jalr    $t9
     nop
    lw      $ra,20($sp)
    lw      $sp,16($sp)
    jr      $ra
     nop
