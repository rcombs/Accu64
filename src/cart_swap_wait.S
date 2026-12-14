.text
.set noreorder

.global accu_cart_swap_wait
.ent accu_cart_swap_wait
accu_cart_swap_wait:
1:
    b 1b
     nop

.global accu_cart_swap_resume
accu_cart_swap_resume:
    jr $ra
     nop
.end accu_cart_swap_wait
