#include "../../tests/mi_branch_exl/layout.h"

    .set noreorder
    .section .text.mi_branch_exl,"ax",@progbits

    .balign 32
    .globl mi_branch_enter
    .ent mi_branch_enter
mi_branch_enter:
    /* a0 is the uncached trace and a1 is the masked, non-EXL Status.
       a2 is the arm kind and a3 is the handler's frame index. */
    lw      $a2,ARM_KIND($a0)
    move    $a3,$zero
    bnez    $a2,control
     nop

    /* Keep the entire two-word branch loop hot, then use one of
       eight entries into the same straight-line NOP lead-in. */
    lui     $t0,%hi(mi_idle_branch)
    addiu   $t0,$t0,%lo(mi_idle_branch)
    cache   0x14,0($t0)
    lui     $t0,%hi(lead_in)
    addiu   $t0,$t0,%lo(lead_in)
    cache   0x14,0($t0)
    lw      $t1,ARM_SHIFT($a0)
    sll     $t1,$t1,2
    addu    $t0,$t0,$t1
    mfc0    $t1,$9
    li      $t2,TIMEOUT_COUNT
    addu    $t2,$t1,$t2
    mtc0    $t2,$11
    sw      $t2,ARM_COMPARE($a0)
    mfc0    $t1,$9
    sw      $t1,ARM_ENABLE($a0)
    ori     $t2,$a1,0x8401
    mtc0    $t2,$12
    nop
    nop
    nop
    jr      $t0
     nop

    .balign 32
lead_in:
    .rept SHIFTS
    nop
    .endr
    .balign 32
    .globl mi_idle_branch
mi_idle_branch:
    b       mi_idle_branch
     nop

control:
    li      $t0,SYSCALL_DELAY
    beq     $a2,$t0,mi_control_delay
     nop
    .globl mi_control_direct
mi_control_direct:
    syscall
    b       unexpected_fallthrough
     nop
    .globl mi_control_delay
mi_control_delay:
    b       unexpected_fallthrough
     syscall

    .globl mi_branch_return
mi_branch_return:
    mfc0    $t0,$12
    li      $t1,1
    sw      $t0,ARM_RETURN_STATUS($a0)
    jr      $ra
     sw     $t1,ARM_RETURN($a0)

    .end mi_branch_enter

    .balign 32
    .globl mi_branch_vector
    .ent mi_branch_vector
mi_branch_vector:
    /* The vector JMP delay slot supplies the earliest Count sample.
       All scratch registers are caller-saved in the assembly caller. */
    sll     $k0,$a3,5
    addu    $k0,$a0,$k0
    addiu   $k0,$k0,ARM_OUTER
    sw      $k1,ENTRY_COUNT($k0)
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$12
    lui     $t3,0xa430
    mfc0    $t4,$9
    lw      $t5,8($t3)
    mfc0    $t6,$9
    lui     $t7,0xa440
    lw      $t8,16($t7)
    sw      $t0,ENTRY_CAUSE($k0)
    sw      $t1,ENTRY_EPC($k0)
    sw      $t2,ENTRY_STATUS($k0)
    sw      $t4,ENTRY_MI_LO($k0)
    sw      $t6,ENTRY_MI_HI($k0)
    sw      $t5,ENTRY_MI($k0)
    sw      $t8,ENTRY_BEAM($k0)
    bnez    $a3,finish
     li     $a3,1

    /* Keep the outer EXL and pending MI.VI through the nested snapshot.
       The RI and BREAK are sequential instructions outside delay slots. */
    bnez    $a2,nested_break
     nop
    .globl mi_nested_ri
mi_nested_ri:
    .word   0x7c00003f
    b       unexpected_fallthrough
     nop
nested_break:
    break   0x31
    b       unexpected_fallthrough
     nop

finish:
    sw      $zero,16($t7)
    sync
    lw      $t5,8($t3)
    sw      $t5,ARM_ACK($a0)
    /* Park the watchdog after either entry path. */
    mfc0    $t4,$9
    lui     $t5,0x4000
    addu    $t4,$t4,$t5
    mtc0    $t4,$11
    lui     $t2,%hi(mi_branch_return)
    addiu   $t2,$t2,%lo(mi_branch_return)
    mtc0    $t2,$14
    ori     $t2,$a1,2
    mtc0    $t2,$12
    nop
    nop
    nop
    eret
     nop

unexpected_fallthrough:
    lui     $t7,0xa440
    lui     $t3,0xa430
    b       finish
     nop
    .end mi_branch_vector
