#include "ifetch_demand.inc"

    .section .text.accu_ifetch_scan_measure,"ax",@progbits
    .set noreorder
    .set noat
    accu_ifetch_wrapper
    .globl accu_ifetch_scan_measure, accu_ifetch_scan_end
    .ent accu_ifetch_scan_measure
accu_ifetch_scan_measure:
    accu_ifetch_prime accu_ifetch_scan_count
    lui   $t3,%hi(.Ldelay)
    addiu $t3,$t3,%lo(.Ldelay)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    sync
    lui   $t3,0xa440
    addiu $t3,$t3,16     /* VI_CURRENT */
    lw    $t6,12($a3)    /* Desired even beam line, or zero for format-off. */
    lw    $t7,16($a3)    /* Count delay after the new-line read. */
    lui   $v1,0x20       /* Bound the wait to 0x200000 Count. */
    mfc0  $a0,$9
    beqz  $t6,.Loff
     addiu $v0,$t6,-2
.Lseek_previous:
    mfc0  $t4,$9
    lw    $t0,0($t3)
    subu  $t1,$t4,$a0
    andi  $t0,$t0,0x3fe
    beq   $t0,$v0,.Ledge
     sltu $t1,$t1,$v1
    bnez  $t1,.Lseek_previous
     nop
    jr    $ra
     nop
.Ledge:
    mfc0  $t0,$9
    lw    $t5,0($t3)
    mfc0  $t9,$9
    andi  $t1,$t5,0x3fe
    beq   $t1,$t6,.Ldelay
     subu $t1,$t0,$a0
    sltu  $t1,$t1,$v1
    bnez  $t1,.Ledge
     move $t4,$t0
    jr    $ra
     nop
.Loff:
    move  $t4,$a0
    move  $t9,$a0
    move  $t5,$zero
.Ldelay:
    /* From the final beam read up to the measured JALR, only cached
       instructions and CP0 reads execute. */
    move  $t8,$ra
    lui   $ra,%hi(.Lreturn)
    addiu $ra,$ra,%lo(.Lreturn)
.Lwait:
    mfc0  $t0,$9
    subu  $t0,$t0,$t9
    sltu  $t0,$t0,$t7
    bnez  $t0,.Lwait
     nop
    j     accu_ifetch_scan_count
     nop
.Lreturn:
    lw    $t0,0($t3)
    sw    $t4,20($a3)
    sw    $t9,24($a3)
    sw    $t5,28($a3)
    sw    $t0,32($a3)
    jr    $t8
     nop
accu_ifetch_scan_end:
    .end accu_ifetch_scan_measure

    .balign IFETCH_LINE_BYTES
    .globl accu_ifetch_scan_count
accu_ifetch_scan_count:
    accu_ifetch_count_body
    accu_ifetch_wrapper_end
