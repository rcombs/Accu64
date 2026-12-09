#include "ifetch_demand.inc"

    .section .text.accu_ifetch_refresh_at,"ax",@progbits
    .set noreorder
    .set noat
    accu_ifetch_wrapper
    .globl accu_ifetch_refresh_at, accu_ifetch_refresh_end
    .ent accu_ifetch_refresh_at
accu_ifetch_refresh_at:
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    accu_ifetch_prime accu_ifetch_refresh_count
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
    lui   $s0,0xa440
    lui   $s1,0xa450
    .balign 32
.Lwait:
    mfc0  $t0,$9
    subu  $t0,$t0,$a0
    bltz  $t0,.Lwait
     nop
    lw    $t4,12($s1)     /* AI status before the Count-stamped reads. */
    mfc0  $s2,$9
    lw    $s3,16($s0)
    mfc0  $s4,$9
    mfc0  $s5,$9
    lw    $s6,4($s1)
    mfc0  $s7,$9
    j     accu_ifetch_refresh_count
     nop
.Lreturn:
    mfc0  $t0,$9
    lw    $t1,4($s1)
    mfc0  $t2,$9
    mfc0  $t3,$9
    lw    $t5,16($s0)
    mfc0  $t6,$9
    lw    $t7,12($s1)
    sw    $s2,16($a3)
    sw    $s3,20($a3)
    sw    $s4,24($a3)
    sw    $s5,28($a3)
    sw    $s6,32($a3)
    sw    $s7,36($a3)
    sw    $t0,40($a3)
    sw    $t1,44($a3)
    sw    $t2,48($a3)
    sw    $t3,52($a3)
    sw    $t5,56($a3)
    sw    $t6,60($a3)
    sw    $t4,64($a3)
    sw    $t7,68($a3)
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $t8
     addiu $sp,$sp,64
accu_ifetch_refresh_end:
    .end accu_ifetch_refresh_at

    .balign IFETCH_LINE_BYTES
    .globl accu_ifetch_refresh_count
accu_ifetch_refresh_count:
    accu_ifetch_count_body
    accu_ifetch_wrapper_end
