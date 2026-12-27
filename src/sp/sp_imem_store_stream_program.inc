    .section .rodata.sp_imem_store_stream,"a",@progbits
    .balign 32

    /* Only the SW and follower slots are patched. Each
       image can execute from either SP bank at the same local offset. */
    .globl stt_single_body, stt_single_follow
stt_single_body:
    .rept 3                     /* Slide the SW before a fixed follower. */
    nop
    .endr
stt_single_follow:
    nop
    move  $v0,$t2
    .rept 3
    nop
    .endr
    sync
    jr    $ra
     nop
    .org stt_single_body+SNL_BODY_BYTES

    .globl stt_train_body, stt_train_follow
stt_train_body:
    .rept 4                     /* Right-align each train to the last slot. */
    nop
    .endr
stt_train_follow:
    nop
    move  $v0,$t2
    .rept 3
    nop
    .endr
    sync
    jr    $ra
     nop
    .org stt_train_body+SNL_BODY_BYTES

    .globl stt_loop_body, stt_loop_offer, stt_loop_follow
stt_loop_body:
    addiu $t6,$zero,SNL_ITERATIONS
    move  $v0,$zero
stt_loop_offer:
    nop
stt_loop_follow:
    nop
    sll   $v0,$v0,1
    xor   $v0,$v0,$t2
    addiu $t6,$t6,-1
    bnez  $t6,stt_loop_offer
     nop
    .rept 3
    nop
    .endr
    sync
    jr    $ra
     nop
    .org stt_loop_body+SNL_BODY_BYTES

    .globl stt_register
stt_register:
    move  $t2,$a0
