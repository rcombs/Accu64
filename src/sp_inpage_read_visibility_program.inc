    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.161.read_visibility,"a",@progbits
    .balign 8
    .globl accu_brv_post_offer, accu_brv_end
accu_brv_post_offer:
    mtc0    $12,$4                   /* Same slot 1 as BVR1. */
                                     /* Slots 2 through 145. */
    .rept 144
    nop
    .endr
    sw      $15,8($0)                /* One tap, published after the aperture. */
    break   0
accu_brv_end:
    .set pop
