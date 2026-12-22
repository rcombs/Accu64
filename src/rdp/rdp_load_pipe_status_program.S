#include "rdp_load_pipe_status_layout.h"

    .set noreorder
    .set noat
    .section .rodata.rdp_load_pipe_status,"a",@progbits
    .balign 32
    .globl accu_load_status_launch

    .macro wait_count deadline
1:  mfc0    $t4,$9
    nop
    subu    $t5,$t4,\deadline
    bltz    $t5,1b
     nop
    .endm

    .macro end_offer deadline, record
    wait_count \deadline
    mfc0    $t4,$9
    sw      $a0,4($t0)
    sync
    mfc0    $t5,$9
    subu    $t4,$t4,$t2
    subu    $t5,$t5,$t2
    sw      $t4,LOAD_STATUS_OFFERS+\record($a3)
    sw      $t5,LOAD_STATUS_OFFERS+\record+4($a3)
    addiu   $a0,$a0,256
    .endm

/* a0: START address, a1: second data END age, a2: selector,
   a3: fixed live record. Keep the cut in registers through the second END. */
accu_load_status_launch:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    lw      $zero,0($a3)
    lw      $zero,16($a3)
    lw      $zero,32($a3)
    lw      $zero,48($a3)
    li      $t0,LOAD_STATUS_ADDRESS
    addiu   $t1,$t0,.Lstatus_end-accu_load_status_launch
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa410
    lui     $t1,0xa430
    srl     $t8,$a2,24
    andi    $t9,$a2,0xffff
    srl     $t7,$a2,16
    andi    $t7,$t7,1
    move    $s2,$zero
    move    $s3,$zero
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    sw      $a0,0($t0)
    sync
    mfc0    $t2,$9
    addiu   $a0,$a0,32
    addiu   $t6,$t2,LOAD_STATUS_PREFIX_AGE
    end_offer $t6,0
    addiu   $t6,$t2,LOAD_STATUS_FIRST_AGE
    end_offer $t6,8
    bnez    $t7,2f
     addu   $a1,$a1,$t2
    bal     .Lstatus_cut
     addu   $t6,$t6,$t9
2:  end_offer $a1,16
    beqz    $t7,3f
     nop
    bal     .Lstatus_cut
     addu   $t6,$a1,$t9
3:  sw      $t2,LOAD_STATUS_EPOCH($a3)
    subu    $s0,$s0,$t2
    subu    $s1,$s1,$t2
    sw      $s0,LOAD_STATUS_PROBE($a3)
    sw      $s1,LOAD_STATUS_PROBE+4($a3)
    sw      $s2,LOAD_STATUS_PROBE+8($a3)
    sw      $s3,LOAD_STATUS_PROBE+12($a3)
    sw      $s4,LOAD_STATUS_PROBE+16($a3)
    sw      $s5,LOAD_STATUS_PROBE+20($a3)
    sw      $s6,LOAD_STATUS_PROBE+24($a3)
    sw      $s7,LOAD_STATUS_PROBE+28($a3)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

.Lstatus_cut:
    beqz    $t8,.Lstatus_only
     addiu  $t3,$zero,1
    beq     $t8,$t3,.Lstatus_first
     addiu  $t3,$zero,2
    bne     $t8,$t3,.Lstatus_counters
     nop
    wait_count $t6
    mfc0    $s0,$9
    lw      $s4,4($t0)
    lw      $s3,8($t0)
    lw      $s2,12($t0)
    lw      $s5,8($t1)
    jr      $ra
     mfc0   $s1,$9
.Lstatus_only:
    wait_count $t6
    mfc0    $s0,$9
    lw      $s2,12($t0)
    jr      $ra
     mfc0   $s1,$9
.Lstatus_first:
    wait_count $t6
    mfc0    $s0,$9
    lw      $s4,4($t0)
    lw      $s2,12($t0)
    lw      $s3,8($t0)
    lw      $s5,8($t1)
    jr      $ra
     mfc0   $s1,$9
.Lstatus_counters:
    wait_count $t6
    mfc0    $s0,$9
    lw      $s6,16($t0)
    lw      $s7,28($t0)
    jr      $ra
     mfc0   $s1,$9
    .balign 32
.Lstatus_end:
    .org accu_load_status_launch + LOAD_STATUS_CODE_BYTES
