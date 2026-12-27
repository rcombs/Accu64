    .section .rodata.sp_consumer_spacing,"a",@progbits
    .balign 32

    /* Both loop back edges execute the same number of instructions
       between iterations. The earlier back edge reaches the NOP
       before SW. The later back edge reaches SW itself. */
    .macro spu_image name, trips, backedge
    .globl \name, \name\()_offer, \name\()_follow, \name\()_use
\name:
    addiu $t6,$zero,\trips
    move  $v0,$a0
    nop
.Llead\@:
    nop
\name\()_offer:
    nop
\name\()_follow:
    move  $t2,$a0
\name\()_use:
    xor   $t4,$t2,$a0
    sll   $t3,$v0,1
    /* These two producers are independent. Swap them to insert the
       load delay instruction (VR4300 UM §4.3) without changing their
       operands or the result accumulated on each trip. */
    xor   $v0,$t3,$t4
    addiu $t6,$t6,-1
    .if \backedge == 2
    bnez  $t6,.Llead\@
    .else
    nop
    .endif
    .if \backedge == 1
    bnez  $t6,\name\()_offer
    .else
    nop
    .endif
    nop
    .rept 3
    nop
    .endr
    sync
    jr    $ra
     nop
    .org \name+SNL_BODY_BYTES
    .endm

    spu_image spu_single,1,0
    spu_image spu_target,SNL_ITERATIONS,1
    spu_image spu_lead,SNL_ITERATIONS,2
