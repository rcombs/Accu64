#include "ifetch_demand.inc"

    .section .text.accu_ifetch_empty_measure,"ax",@progbits
    .set noreorder
    .set noat
    accu_ifetch_wrapper
    .globl accu_ifetch_empty_measure, accu_ifetch_empty_end
    .ent accu_ifetch_empty_measure
accu_ifetch_empty_measure:
    accu_ifetch_prime accu_ifetch_empty_count
    lui   $t3,%hi(.Lseek)
    addiu $t3,$t3,%lo(.Lseek)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    cache 0x14,64($t3)
    cache 0x14,96($t3)
    cache 0x14,128($t3)
    cache 0x14,160($t3)
    cache 0x14,192($t3)
    sync
    lui   $t3,0xa440
    lw    $t6,12($a3)    /* Anchor line, one scanline before the target edge. */
    addiu $v0,$t6,-2
    lw    $t7,16($a3)    /* Delay from first anchor-line read. */
    lui   $v1,0x20
    mfc0  $a0,$9
    .balign 32
.Lseek:
    mfc0  $t4,$9
    lw    $t0,16($t3)
    subu  $t1,$t4,$a0
    andi  $t0,$t0,0x3fe
    beq   $t0,$v0,.Ledge
     sltu $t1,$t1,$v1
    bnez  $t1,.Lseek
     nop
    jr    $ra
     nop
.Ledge:
    mfc0  $t0,$9
    lw    $a2,16($t3)
    mfc0  $t9,$9
    andi  $t1,$a2,0x3fe
    beq   $t1,$t6,.Ldelay
     subu $t1,$t0,$a0
    sltu  $t1,$t1,$v1
    bnez  $t1,.Ledge
     move $t4,$t0
    jr    $ra
     nop
.Ldelay:
    move  $t8,$ra
    lui   $ra,%hi(.Lreturn)
    addiu $ra,$ra,%lo(.Lreturn)
    lui   $v1,0xa450
    addu  $t7,$t7,$t9
.Lwait:
    mfc0  $t0,$9
    subu  $t0,$t0,$t7
    bltz  $t0,.Lwait
     nop
    lw    $a2,16($t3)
    lw    $t5,4($v1)
    j     accu_ifetch_empty_count
     nop
.Lreturn:
    lw    $t7,4($v1)
    mfc0  $t6,$9
    lw    $t1,16($t3)
    mfc0  $t0,$9
    sw    $t4,20($a3)
    sw    $t9,24($a3)
    sw    $a2,28($a3)
    sw    $t1,32($a3)
    sw    $t6,36($a3)
    sw    $t0,40($a3)
    or    $t5,$t5,$t7
    sw    $t5,44($a3)
    jr    $t8
     nop
accu_ifetch_empty_end:
    .end accu_ifetch_empty_measure

    .balign IFETCH_LINE_BYTES
    .globl accu_ifetch_empty_count
accu_ifetch_empty_count:
    accu_ifetch_count_body
    accu_ifetch_wrapper_end
