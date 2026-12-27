#include "sp_narrow_load_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_narrow_loads,"a",@progbits
    .balign 32

    .macro take op,dest,offset
    .ifc \op,reg
    or    \dest,$a0,$zero
    .else
    \op   \dest,\offset($a1)
    .endif
    .endm

    /* Each image runs at the same offset in the three code memories.
       Keep the consumer chain and all non-load slots fixed across
       widths, including when the other three offers are register moves. */
    .macro span label,op,stride,burst,store=0
    .globl \label
\label:
    .if \store
    sb    $a0,0($a1)
    .else
    nop
    .endif
    take  \op,$t2,0
    .if \burst
    take  \op,$t3,\stride
    .else
    take  reg,$t3,0
    .endif
    sll   $t3,$t3,1
    xor   $v0,$t2,$t3
    nop
    .if \burst
    take  \op,$t4,2*\stride
    take  \op,$t5,3*\stride
    .else
    take  reg,$t4,0
    take  reg,$t5,0
    .endif
    sll   $t4,$t4,3
    addu  $v0,$v0,$t4
    sll   $t5,$t5,5
    jr    $ra
     xor  $v0,$v0,$t5
    .org \label+SNL_BODY_BYTES
    .endm

    span snl_single_reg,reg,0,0
    span snl_single_lb,lb,1,0
    span snl_single_lbu,lbu,1,0
    span snl_single_lh,lh,2,0
    span snl_single_lhu,lhu,2,0
    span snl_single_lw,lw,4,0
    span snl_burst_reg,reg,0,1
    span snl_burst_lb,lb,1,1
    span snl_burst_lbu,lbu,1,1
    span snl_burst_lh,lh,2,1
    span snl_burst_lhu,lhu,2,1
    span snl_burst_lw,lw,4,1
    span snl_single_sb,lbu,1,0,1

    /* Match the three byte reads of the halted-DMEM calibration loop.
       Both real data values and the register control are nonzero, so
       the two load-dependent branches have identical expected paths. */
    .macro loop label,op,store=0
    .globl \label
\label:
    or    $v0,$zero,$zero
    addiu $t6,$zero,SNL_ITERATIONS
1:
    .if \store
    sb    $a0,0($a1)
    .else
    nop
    .endif
    take  \op,$t2,0
    bnez  $t2,2f
     nop
    xori  $v0,$v0,0xc541
2:
    take  \op,$t3,0
    andi  $t3,$t3,0x5a
    take  \op,$t4,0
    bnez  $t4,3f
     sll  $v0,$v0,1
    xori  $v0,$v0,0x26be
3:
    xor   $t2,$t2,$t3
    xor   $v0,$v0,$t2
    addiu $t6,$t6,-1
    bnez  $t6,1b
     nop
    jr    $ra
     nop
    .org \label+SNL_BODY_BYTES
    .endm

    loop snl_loop_reg,reg
    loop snl_loop_lbu,lbu
    loop snl_loop_sb,lbu,1

#include "sp_narrow_store_fetch_program.inc"
#include "sp_posted_store_distance_program.inc"
#include "sp_imem_store_stream_program.inc"
#include "sp_consumer_spacing_program.inc"
