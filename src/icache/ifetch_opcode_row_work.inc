#include "../../tests/ifetch_uncached/row13.h"

    .set noreorder
    .text
    .balign 32
    .globl measure_row13, row13_hot, row13_hot_end
    .ent measure_row13
measure_row13:
    addiu   $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    move    $s1,$a1
    lw      $s2,TARGET_CYCLE($a1)
    lw      $s3,DEADLINE($a1)
    addiu   $s3,$s3,-56
    la      $s6,.Lopening
    b       row13_hot
     nop

    .balign 32
row13_hot:
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    bltz    $t0,row13_hot
     nop

    /* Infer the second read's half from its preceding sample. Every
       path through the sled reaches the same cached call instruction. */
    mfc0    $t0,$9
    mfc0    $t1,$9
    nop
    nop
    subu    $t2,$t1,$t0
    sltiu   $t2,$t2,1
    sll     $t3,$t1,1
    addu    $t3,$t3,$t2
    subu    $t3,$s2,$t3
    addiu   $t3,$t3,-24
    sltiu   $t4,$t3,129
    beqz    $t4,.Lopening
     nop
    sll     $t3,$t3,2
    subu    $t3,$s6,$t3
    jr      $t3
     nop

    .rept 128
    nop
    .endr
.Lopening:
    /* Same 3/5-cycle opening and 3/3-cycle closing stamp layout as the
       production phase reconstruction, with a cached JALR between. */
    mfc0    $s3,$9
    nop
    nop
    mfc0    $s4,$9
    nop
    nop
    nop
    nop
    mfc0    $s5,$9
    jalr    $s0
     ori    $a0,$zero,LOOP_REPEATS
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    sw      $s3,OPEN_0($s1)
    sw      $s4,OPEN_1($s1)
    sw      $s5,OPEN_2($s1)
    sw      $t2,CLOSE_0($s1)
    sw      $t3,CLOSE_1($s1)
    sw      $t4,CLOSE_2($s1)
    sw      $t0,INNER_START($s1)
    sw      $v0,INNER_ELAPSED($s1)
    sw      $a0,LOOP_COUNTER($s1)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
row13_hot_end:
    .end measure_row13

    .section .rodata.opcode_row13,"a",@progbits
    .balign 4
    .globl opcode_row13, opcode_row13_end
opcode_row13:
    mfc0    $t0,$9
     nop
1:
#ifdef IFETCH_ROW48
    nop
#else
    .rept 9
    nop
    .endr
#endif
    addiu   $a0,$a0,-1
    bnez    $a0,1b
     nop
    mfc0    $v0,$9
     nop
    subu    $v0,$v0,$t0
    jr      $ra
     nop
opcode_row13_end:
