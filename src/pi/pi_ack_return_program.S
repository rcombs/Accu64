#include "pi_ack_return_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_ack_return_image,"a",@progbits
    .balign 32
    .globl akr_image,akr_end,akr_body,akr_closer,akr_ops
akr_image:
    move    $t0,$sp
    li      $sp,AKR_STACK-64
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    li      $t0,PAR_CODE
    addiu   $t1,$t0,akr_end-akr_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $a0,AKR_ORIGIN($s0)
    lw      $a3,AKR_PHASE($s0)
    lw      $v1,AKR_INPUT($s0)
    move    $v0,$v1
    li      $s1,AKR_RAM
    lui     $s2,0xa460
    lui     $s3,0xa430
    ori     $t8,$zero,2
    mfc0    $s6,$28
    mfc0    $s7,$29
    lw      $t0,0($s1)
    cache   0x05,0($s1)
    nop
    mfc0    $s4,$28
    sync

    /* The guard's DPC origin selects the physical RCP residue. Stack,
       targets, results and instruction fill are ready before the gate. */
    li      $t9,PAR_CODE
    addiu   $t9,$t9,.Lrunway-akr_image+20
    accu_count_phase_jump $a0
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org akr_image+AKR_BODY_PC-36
.Lopen:
    /* VR4300 UM §§4.6.5, 4.9 and 6.3.3. The 3/5 and 3/3 Count
       triplets recover the half clocks around the entire service body. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
akr_body:
    .rept AKR_SLOTS
    nop
    .endr

    /* No trace writes or tag reads inside the measured intervals. */
    sw      $t0,AKR_STAMPS($s0)
    sw      $t1,AKR_STAMPS+4($s0)
    sw      $t2,AKR_STAMPS+8($s0)
    sw      $t3,AKR_STAMPS+12($s0)
    sw      $t4,AKR_STAMPS+16($s0)
    sw      $t5,AKR_STAMPS+20($s0)
    sw      $t6,AKR_ACK_HI($s0)
    sw      $t7,AKR_CLEAR_LO($s0)
    sw      $v0,AKR_VALUE($s0)
    sw      $s4,AKR_TAGS($s0)
    sync
    cache   0x05,0($s1)
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,AKR_TAGS+4($s0)
    mtc0    $s6,$28
    mtc0    $s7,$29
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     move   $sp,$t0
    .balign 32
akr_end:

akr_closer:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9

akr_ops:
    sw      $t0,0($s1)
    sw      $t1,4($s1)
    sw      $t2,8($s1)
    lw      $v0,16($s2)
    sw      $v0,12($s1)
    sw      $v1,12($s1)
    ori     $t8,$zero,2
    sw      $t8,16($s2)
    mfc0    $t6,$9
    sync
    sw      $t2,0($s1)
    sw      $t6,4($s1)
    mfc0    $t7,$9
    lw      $v0,8($s3)
    .set pop
