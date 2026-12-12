#include "rsp_foreground.h"
#include "rsp_vector_issue.h"

    .set noreorder
    .set mips3
    .set noat
    .section .text.accu64.after_scopes.final.4.rsp_vector_dma_cpu,"ax",@progbits
    .balign 32

    /* Wait on Count only. Keep plan, live registers and clocks off the bus
       from VI alignment through the end of the resident worker. */
    .macro gate deadline
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
     nop
    .endm

    .globl accu_rvd_cpu, accu_rvd_cpu_end, accu_rvd_release
    .globl accu_rvd_offer_a, accu_rvd_offer_b, accu_rvd_tap
accu_rvd_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    move    $s0,$a1
    lw      $s1,0($a0)                 /* first offered age */
    lw      $s2,4($a0)                 /* second offered age */
    lw      $s3,8($a0)                 /* first address/value */
    lw      $s4,12($a0)
    lw      $s5,16($a0)                /* second address/value */
    lw      $s6,20($a0)
    lw      $s7,24($a0)                /* one sample address */
    lw      $fp,28($a0)                /* sample age */

    li      $t0,ACCU_SCRATCH_BASE+FG_CODE_OFFSET
    addiu   $t1,$t0,FG_CODE_BYTES-32
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,32

    lui     $a0,0xa440
    mfc0    $v1,$9
    li      $a1,3000000
.Lprevious:
    mfc0    $t4,$9
    lw      $t0,16($a0)
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-190
    beqz    $t0,.Ledge
     subu   $t1,$t4,$v1
    sltu    $t1,$t1,$a1
    bnez    $t1,.Lprevious
     nop
    b       .Lrestore
     li     $v0,1
.Ledge:
    mfc0    $t2,$9
    lw      $t0,16($a0)
    mfc0    $t5,$9
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-192
    beqz    $t0,.Lstop
     subu   $t1,$t5,$v1
    move    $t4,$t2
    sltu    $t1,$t1,$a1
    bnez    $t1,.Ledge
     nop
    b       .Lrestore
     li     $v0,1

.Lstop:
    sw      $zero,0($a0)
    sw      $zero,16($a0)
    sync
    mfc0    $t6,$9
    addiu   $t3,$t5,RVD_RELEASE_AGE
    lui     $t2,0xa404
    li      $v0,FG_RELEASE
    gate    $t3
    mfc0    $t7,$9
accu_rvd_release:
    sw      $v0,16($t2)
    sync
    mfc0    $t8,$9
    addu    $s1,$s1,$t8
    addu    $s2,$s2,$t8
    addu    $fp,$fp,$t8

    gate    $s1
    mfc0    $t9,$9
accu_rvd_offer_a:
    sw      $s4,0($s3)                /* NOP for this client's sham */
    mfc0    $v1,$9
    gate    $s2
    mfc0    $a0,$9
accu_rvd_offer_b:
    sw      $s6,0($s5)                /* NOP for this client's sham */
    mfc0    $a1,$9

    gate    $fp
    mfc0    $a2,$9
accu_rvd_tap:
    lw      $v0,0($s7)                /* OR v0,zero,zero for no bus access */
    mfc0    $a3,$9
    li      $t3,RVD_WAIT_AGE
    addu    $t3,$t3,$t8
    gate    $t3
    mfc0    $t3,$9

    sw      $t4,0($s0)
    sw      $t5,4($s0)
    sw      $t6,8($s0)
    sw      $t7,12($s0)
    sw      $t8,16($s0)
    sw      $t9,20($s0)
    sw      $v1,24($s0)
    sw      $a0,28($s0)
    sw      $a1,32($s0)
    sw      $a2,36($s0)
    sw      $a3,40($s0)
    sw      $v0,44($s0)
    sw      $t3,48($s0)
    sync
    move    $v0,$zero
.Lrestore:
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_rvd_cpu+FG_CODE_BYTES
accu_rvd_cpu_end:
