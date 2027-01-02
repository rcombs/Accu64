#include "scalar_register_lanes_layout.h"

    .set noreorder
    .set noat
    .section .rodata.scalar_register_lanes,"a",@progbits
    .balign 32

    .macro read op,reg
    .ifc \op,sham
    or      \reg,$a0,$zero
    .else
    \op     \reg,0($a1)
    .endif
    .endm

    /* All images execute at the same scratch PC. The driver sets the
       immediate on actual reads. VR4300 UM §4.6.5 describes the slot
       immediately after a load. Compare use there and one slot later. */
    .macro body op,shape
    .Lbegin\@:
    read    \op,$v0
    .if \shape == 2
    read    \op,$t3
    read    \op,$t4
    read    \op,$t5
    dsrl32  $t6,$v0,0
    .else
    .if \shape == 1
    dsrl32  $t6,$v0,0
    or      $t3,$a0,$zero
    .else
    or      $t3,$a0,$zero
    dsrl32  $t6,$v0,0
    .endif
    or      $t4,$a0,$zero
    or      $t5,$a0,$zero
    .endif
    /* Drain all four GPRs and include the first result's upper word in
       the 32-bit signature returned through the shared Count sampler. */
    sll     $t3,$t3,3
    sll     $t4,$t4,7
    sll     $t5,$t5,11
    addu    $v0,$v0,$t3
    xor     $v0,$v0,$t4
    addu    $v0,$v0,$t5
    jr      $ra
     xor    $v0,$v0,$t6
    .org .Lbegin\@ + MRL_BODY_BYTES
    .endm

    .globl mrl_bodies
mrl_bodies:
    .irp op,sham,lw,lb,lbu,lh,lhu
    body \op,0
    body \op,1
    body \op,2
    .endr

    .globl mrl_sem_body
mrl_sem_body:
    nop
    jr      $ra
     nop
    .org mrl_sem_body + 32
