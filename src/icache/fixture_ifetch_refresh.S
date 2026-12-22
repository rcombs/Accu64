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

    .section .rodata.accu64.after_scopes.final.90.ifetch_edge,"a",@progbits
    .balign 32
    .globl accu_ifetch_edge_image, accu_ifetch_edge_end
    .globl accu_ifetch_edge_i_count, accu_ifetch_edge_d_count

/* Independent refresh-enabled observer. The original IRF1 wrapper
   stays fixed. This image keeps the first following VI transition in
   the same warmed path as the demand and its closing beam read. */
accu_ifetch_edge_image:
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    move  $t8,$ra
    bal   1f
     nop
1:  addiu $t0,$ra,.Ledge_hot-1b
    addiu $t1,$ra,accu_ifetch_edge_end-1b
2:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,2b
     nop
    .balign 32
.Ledge_hot:
    move  $t0,$a3
    addiu $t1,$a3,144
3:  lw    $zero,0($t0)
    addiu $t0,$t0,16
    bne   $t0,$t1,3b
     nop
    andi  $t0,$a2,2
    bnez  $t0,.Ledge_data
     andi $t0,$a2,1

    addiu $t9,$ra,accu_ifetch_edge_i_count-1b
    cache 0x10,-32($a0)
    cache 0x14,-32($a0)
    cache 0x10,32($a0)
    cache 0x14,32($a0)
    cache 0x10,0($a0)
    bnez  $t0,.Ledge_prepare_done
     nop
    b     .Ledge_prepare_done
     cache 0x14,0($a0)
.Ledge_data:
    addiu $t9,$ra,accu_ifetch_edge_d_count-1b
    lw    $t1,0($a1)
    beqz  $t0,.Ledge_prepare_done
     nop
    cache 0x11,0($a1)
.Ledge_prepare_done:
    sync
    lw    $a0,12($a3)
    lui   $s0,0xa440
    lui   $s1,0xa450
4:  mfc0  $t0,$9
    subu  $t0,$t0,$a0
    bltz  $t0,4b
     nop
    lw    $t4,12($s1)
    mfc0  $s2,$9
    lw    $s3,16($s0)
    mfc0  $s4,$9
    mfc0  $s5,$9
    lw    $s6,4($s1)
    mfc0  $s7,$9
    jr    $t9
     nop

    .balign 32
accu_ifetch_edge_i_count:
    mfc0  $a0,$9
    nop
    nop
    jalr  $t2,$a1
     nop
    mfc0  $a2,$9
    b     .Ledge_close
     nop
    .balign 32
accu_ifetch_edge_d_count:
    mfc0  $a0,$9
    lw    $v0,0($a1)
    xori  $v0,$v0,1
    mfc0  $a2,$9

.Ledge_close:
    mfc0  $t0,$9
    lw    $t1,4($s1)
    mfc0  $t2,$9
    mfc0  $t3,$9
    lw    $t5,16($s0)
    mfc0  $t6,$9
    lw    $t7,12($s1)
    sw    $a0,0($a3)
    sw    $a2,4($a3)
    sw    $v0,8($a3)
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
    addiu $a0,$t6,IFETCH_NEXT_EDGE_LIMIT
5:  mfc0  $t0,$9
    lw    $t1,16($s0)
    mfc0  $t2,$9
    xor   $t4,$t1,$t5
    andi  $t4,$t4,0x3fe
    bnez  $t4,6f
     subu $t4,$t2,$a0
    bgez  $t4,7f
     nop
    move  $t3,$t0
    move  $t5,$t1
    b     5b
     move $t6,$t2
6:  sw    $t3,120($a3)
    sw    $t5,124($a3)
    sw    $t6,128($a3)
    sw    $t0,132($a3)
    sw    $t1,136($a3)
    sw    $t2,140($a3)
7:  ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $t8
     addiu $sp,$sp,64
    .balign 32
accu_ifetch_edge_end:
