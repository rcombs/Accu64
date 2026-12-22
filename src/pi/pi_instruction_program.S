#include "pi_instruction_layout.h"
#include "rdram_fixtures.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_instruction,"a",@progbits
    .balign 32
    .globl pip_image
pip_image:
    /* The entire launch, poll, cached target, CACHE operation and return
       live in this copied image. Warm after entering through KSEG1. */
    li      $t0,ACCU_SCRATCH_BASE+PIP_CODE_OFFSET
    addiu   $t1,$t0,PIP_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,ACCU_SCRATCH_BASE+PIP_CODE_OFFSET+PIP_WARM
    jr      $t0
     nop

    .org pip_image+PIP_WARM
    li      $a1,0xa4600000
    li      $a2,0xa4300008
    lw      $t8,4($a0)
    lw      $t7,8($a0)
    lw      $t6,16($a0)
    lw      $t0,16($a1)
    sw      $t0,44($a0)
    /* JALR uses a3 as its link; the caller's ra stays intact. */
    jalr    $a3,$t8
     move   $v0,$t6
    sw      $v0,20($a0)

    li      $t0,0x1fffffff
    and     $t0,$t8,$t0
    sw      $t0,0($a1)
    sw      $t7,4($a1)
    sync
    li      $t0,31
    sw      $t0,12($a1)
    mfc0    $t5,$9
    /* Require idle plus completion, so a posted launch cannot look done.
       A fixed 30 ms Count budget avoids SDK state inside this loop. */
.Lpip_poll:
    lw      $t0,16($a1)
    andi    $t1,$t0,11
    li      $t2,8
    beq     $t1,$t2,.Lpip_complete
     nop
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    li      $t2,1406250
    sltu    $t2,$t4,$t2
    bnez    $t2,.Lpip_poll
     nop
    li      $t0,1
    sw      $t0,40($a0)
    b       .Lpip_finish
     nop
.Lpip_complete:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    sw      $t4,68($a0)
    lui     $t0,0x2000
    or      $t0,$t8,$t0
    lw      $t0,0($t0)
    sw      $t0,32($a0)
    /* RAM now contains NOPs, while the old instruction must still execute. */
    jalr    $a3,$t8
     move   $v0,$t6
    sw      $v0,24($a0)
    lw      $t0,0($a0)
    beqz    $t0,.Lpip_execute
     li     $t1,1
    beq     $t0,$t1,.Lpip_hit
     li     $t1,2
    beq     $t0,$t1,.Lpip_index
     li     $t1,3
    beq     $t0,$t1,.Lpip_wrong_tag
     nop
    /* Hit invalidation of the neighboring return line leaves target intact. */
    cache   0x10,32($t8)
    b       .Lpip_execute
     nop
.Lpip_hit:
    cache   0x10,0($t8)
    b       .Lpip_execute
     nop
.Lpip_index:
    addiu   $t0,$t8,0x4000
    cache   0x00,0($t0)
    b       .Lpip_execute
     nop
.Lpip_wrong_tag:
    addiu   $t0,$t8,0x4000
    cache   0x10,0($t0)
.Lpip_execute:
    jalr    $a3,$t8
     move   $v0,$t6
    sw      $v0,28($a0)
.Lpip_finish:
    lw      $t0,16($a1)
    sw      $t0,48($a0)
    lw      $t0,0($a1)
    sw      $t0,52($a0)
    lw      $t0,4($a1)
    sw      $t0,56($a0)
    lw      $t0,0($a2)
    sw      $t0,60($a0)
    li      $t0,2
    sw      $t0,16($a1)
    sync
    lw      $t0,0($a2)
    sw      $t0,64($a0)
    li      $t0,PIP_DONE
    sw      $t0,36($a0)
    jr      $ra
     nop

    /* PI erases exactly the first line of one function. The following line
       retains its independent local return through a3. A second placement
       checks that the result is not specific to one instruction-cache line. */
    .org pip_image+PIP_TARGET
    ori     $v0,$zero,0x1357
    .org pip_image+PIP_TARGET+32
    jr      $a3
     nop
    .org pip_image+PIP_TARGET+64
    ori     $v0,$zero,0x1357
    .org pip_image+PIP_TARGET+96
    jr      $a3
     nop
    .org pip_image+PIP_CODE_BYTES
    .set pop
