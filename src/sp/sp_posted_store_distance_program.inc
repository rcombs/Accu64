    .section .rodata.sp_posted_store_distance,"a",@progbits
    .balign 32
    .globl spd_load_body, spd_follow_slots
spd_load_body:
    nop                         /* The optional SW occupies this slot. */
spd_follow_slots:
    .rept 4                     /* Slide the load and its consumer together. */
    nop
    .endr
    jr    $ra
     nop
    .org spd_load_body+SNL_BODY_BYTES

    .globl spd_return_body, spd_return_slots, spd_return_delay
spd_return_body:
    move  $t3,$ra
    move  $t2,$ra
    nop
    andi  $v0,$a0,255
spd_return_slots:
    nop
    nop
    nop
    jr    $t2
spd_return_delay:
     nop
    /* Only the SP continuation visits this label. Both alternatives
       return to the same cached closing taps with the same witness. */
    .org spd_return_body+0x40
    jr    $t3
     nop
    .org spd_return_body+SNL_BODY_BYTES

    .globl spd_store, spd_register, spd_lbu, spd_lw, spd_consume, spd_sp_link
spd_store:
    sw    $a0,0($a1)
spd_register:
    andi  $t2,$a0,255
spd_lbu:
    lbu   $t2,0($a1)
spd_lw:
    lw    $t2,0($a1)
spd_consume:
    move  $v0,$t2
spd_sp_link:
    lui   $t2,0xa400
    ori   $t2,$t2,SNL_CODE_OFFSET+0x40
