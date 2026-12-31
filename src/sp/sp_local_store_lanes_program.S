    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_local_store_lanes,"a",@progbits
    .balign 32
    .globl sll_image, sll_image_end, sll_fpu_slot, sll_store_slot, sll_ops, sll_fpu_load
sll_image:
    ld      $t0,0($a1)
    nop
sll_fpu_slot:
    nop
    nop
    nop
    nop
sll_store_slot:
    nop
    nop
    sync
    jr      $ra
     nop
    .org sll_image+64
sll_image_end:

sll_ops:
    nop
    sb      $t0,0($a0)
    sh      $t0,0($a0)
    sw      $t0,0($a0)
    sd      $t0,0($a0)
    swl     $t0,0($a0)
    swr     $t0,0($a0)
    sdl     $t0,0($a0)
    sdr     $t0,0($a0)
    sdc1    $f0,0($a0)
sll_fpu_load:
    dmtc1   $t0,$f0
    .set pop
