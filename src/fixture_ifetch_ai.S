#include "ifetch_demand.inc"

    .section .text.accu_ifetch_ai_at,"ax",@progbits
    .set noreorder
    .set noat
    accu_ifetch_wrapper
    .globl accu_ifetch_ai_at, accu_ifetch_ai_end
    .ent accu_ifetch_ai_at
accu_ifetch_ai_at:
    accu_ifetch_prime accu_ifetch_ai_count
    lui   $t3,%hi(.Lwait)
    addiu $t3,$t3,%lo(.Lwait)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    cache 0x14,64($t3)
    sync
    move  $t8,$ra
    lui   $ra,%hi(.Lreturn)
    addiu $ra,$ra,%lo(.Lreturn)
    lw    $a0,12($a3)
    lui   $t3,0xa450
.Lwait:
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$a0
    bltz  $t0,.Lwait
     nop
    /* Bracket each length observation separately. Keep the pre-demand
       observation in registers so it adds no stores before the Count body. */
    mfc0  $t4,$9
    lw    $t5,4($t3)
    mfc0  $t6,$9
    j     accu_ifetch_ai_count
     nop
.Lreturn:
    mfc0  $t0,$9
    lw    $t1,4($t3)
    mfc0  $t2,$9
    sw    $t4,16($a3)
    sw    $t6,20($a3)
    sw    $t5,24($a3)
    sw    $t0,28($a3)
    sw    $t2,32($a3)
    sw    $t1,36($a3)
    jr    $t8
     nop
accu_ifetch_ai_end:
    .end accu_ifetch_ai_at

    .balign IFETCH_LINE_BYTES
    .globl accu_ifetch_ai_count
accu_ifetch_ai_count:
    accu_ifetch_count_body
    accu_ifetch_wrapper_end
