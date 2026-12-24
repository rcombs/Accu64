#include "hot_annul_load_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.hot_annul_load,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl hal_image, hal_compare, hal_near_first, hal_branch, hal_ops
hal_image:
    /* a0=sample, a1=guarded Count origin, a2=code base, a3=outer phase. */
    move    $t0,$sp
    addiu   $sp,$a2,HAL_STACK_DELTA-80
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)

    addiu   $t0,$a2,HAL_CODE_BYTES
    move    $t1,$a2
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop
    addiu   $t9,$a2,.Lrunway-hal_image+20
    addiu   $a2,$a2,HAL_DATA_DELTA
hal_compare:
    move    $s0,$a2                 /* Taken visit changes the comparator to zero. */
    ori     $v0,$zero,HAL_INDEP_SEED
    lw      $t2,0($a2)
    xor     $t2,$t2,$zero
    cache   0x05,0($a2)
    nop
    nop
    mfc0    $s7,$28
    sync
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Louter_open
     nop

    .org hal_image+HAL_BRANCH_PC-0x50
.Louter_open:
    mfc0    $s1,$9
    nop
    nop
    mfc0    $s2,$9
    .rept 4
    nop
    .endr
    mfc0    $s3,$9

    .org hal_image+HAL_BRANCH_PC-20
    /* SCC1's Count/Cause bracket. The branch begins an I-cache line,
       with LW at +4. VR4300 UM BNEL, §§4.6.5 and 6.3.3. */
    move    $v1,$zero
hal_near_first:
    mfc0    $a1,$9
    mfc0    $t5,$13
    nop
    mfc0    $t6,$9
hal_branch:
    bnel    $a2,$s0,2f
     lw     $v1,0($a2)
2:  xor     $v1,$v1,$zero
    mfc0    $t7,$9
    mfc0    $t8,$13
    nop
    mfc0    $t1,$9

    .org hal_image+HAL_CLOSE_PC
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s6,$9

    /* Read the tags before logging can evict anything. The load address
       and fixed call frame stay live through the closing stamps. */
    cache   0x05,0($a2)
    nop
    nop
    mfc0    $t0,$28
    addiu   $a3,$a2,HAL_BRANCH_PC-HAL_DATA_DELTA
    cache   0x04,0($a3)
    nop
    nop
    mfc0    $t3,$28
    cache   0x04,-4($a3)
    nop
    nop
    mfc0    $t4,$28
    lw      $t9,0($a2)
    sw      $s1,HAL_OUTER($a0)
    sw      $s2,HAL_OUTER+4($a0)
    sw      $s3,HAL_OUTER+8($a0)
    sw      $s4,HAL_OUTER+12($a0)
    sw      $s5,HAL_OUTER+16($a0)
    sw      $s6,HAL_OUTER+20($a0)
    sw      $a1,HAL_INNER($a0)
    sw      $t5,HAL_INNER+4($a0)
    sw      $t6,HAL_INNER+8($a0)
    sw      $t7,HAL_INNER+12($a0)
    sw      $t8,HAL_INNER+16($a0)
    sw      $t1,HAL_INNER+20($a0)
    sw      $v1,HAL_VALUE($a0)
    sw      $v0,HAL_INDEPENDENT($a0)
    sw      $t2,HAL_PRIME($a0)
    sw      $s7,HAL_D_TAGS($a0)
    sw      $t0,HAL_D_TAGS+4($a0)
    sw      $t3,HAL_I_TAGS($a0)
    sw      $t4,HAL_I_TAGS+4($a0)
    sw      $t9,HAL_WORD($a0)
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     move   $sp,$t0

    .org hal_image+HAL_CODE_BYTES
hal_ops:
    bne     $a2,$s0,3f
     nop
3:  move    $s0,$zero
    ori     $v1,$zero,HAL_SCALAR
    xor     $v0,$zero,$zero
    .set pop
