#include "ai_idle_refill_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.3.ai_idle_refill_program,"ax",@progbits
    .balign 32
    .globl accu_ai_idle_refill_program
    .ent accu_ai_idle_refill_program
accu_ai_idle_refill_program:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    bal     .Lbase
     nop
.Lbase:
    addiu   $t0,$ra,accu_ai_idle_refill_program-.Lbase
    addiu   $t1,$t0,AI_REFILL_CODE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync

    lui     $t0,0xa450
    lw      $t1,AIR_ADDRESS($a0)
    lw      $t2,AIR_LENGTH($a0)
    lw      $t3,AIR_DUE($a0)
    lw      $t4,AIR_REG($a0)
    lw      $t5,AIR_DELAY($a0)
    sw      $t1,0($t0)
    sync
    addiu   $t7,$t3,-64
    lui     $t6,0xa440
.Lpre:
    mfc0    $s0,$9
    subu    $t8,$s0,$t7
    bltz    $t8,.Lpre
     nop
    mfc0    $s0,$9
    lw      $s2,16($t6)
    mfc0    $s1,$9
    mfc0    $s3,$9
    lw      $s5,12($t0)
    mfc0    $s4,$9

.Loffer:
    mfc0    $s6,$9
    subu    $t8,$s6,$t3
    bltz    $t8,.Loffer
     nop
    .globl accu_ai_idle_refill_offer
accu_ai_idle_refill_offer:
    mfc0    $s6,$9
    sw      $t2,4($t0)
    mfc0    $s7,$9
    lw      $a1,0($t4)
    mfc0    $a2,$9

    addu    $a3,$s6,$t5
.Lburst:
    mfc0    $v0,$9
    subu    $t8,$v0,$a3
    bltz    $t8,.Lburst
     nop
    mfc0    $v0,$9
    .globl accu_ai_idle_refill_burst
accu_ai_idle_refill_burst:
    lw      $t0,0($t4)
    mfc0    $t1,$9
    lw      $t2,0($t4)
    mfc0    $t3,$9
    lw      $t6,0($t4)
    mfc0    $t5,$9
    lw      $t7,0($t4)
    mfc0    $t8,$9

    /* Use the preceding Count as the lower bound on back-to-back reads. */
    sw      $s0,AIR_BEAM($a0)
    sw      $s1,AIR_BEAM+4($a0)
    sw      $s2,AIR_BEAM+8($a0)
    sw      $s3,AIR_DAC_PHASE($a0)
    sw      $s4,AIR_DAC_PHASE+4($a0)
    sw      $s5,AIR_DAC_PHASE+8($a0)
    sw      $s6,AIR_WRITE($a0)
    sw      $s7,AIR_WRITE+4($a0)
    sw      $s7,AIR_SAMPLES($a0)
    sw      $a2,AIR_SAMPLES+4($a0)
    sw      $a1,AIR_SAMPLES+8($a0)
    sw      $v0,AIR_SAMPLES+12($a0)
    sw      $t1,AIR_SAMPLES+16($a0)
    sw      $t0,AIR_SAMPLES+20($a0)
    sw      $t1,AIR_SAMPLES+24($a0)
    sw      $t3,AIR_SAMPLES+28($a0)
    sw      $t2,AIR_SAMPLES+32($a0)
    sw      $t3,AIR_SAMPLES+36($a0)
    sw      $t5,AIR_SAMPLES+40($a0)
    sw      $t6,AIR_SAMPLES+44($a0)
    sw      $t5,AIR_SAMPLES+48($a0)
    sw      $t8,AIR_SAMPLES+52($a0)
    sw      $t7,AIR_SAMPLES+56($a0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_ai_idle_refill_program + AI_REFILL_CODE_BYTES
    .end accu_ai_idle_refill_program
