#define ZERO_FIRST_STORE
#include "../tests/dcache_zero_phase/layout.h"

    .set noreorder
    .text
    .balign 32
    .globl accu_dcache_zero_scale_load
    .ent accu_dcache_zero_scale_load
accu_dcache_zero_scale_load:
    addiu   $sp,$sp,-48
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s1,$a2
    lui     $s2,0xa440
    lw      $s3,DELAY($s1)
    lui     $t0,0x2000
    or      $a0,$a0,$t0

    la      $t0,.Llaunch
    la      $t1,.Lwarm_end
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync

#include "dcache_zero_phase_launch.inc"
.Lawait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lawait
     nop

    /* No cached target or victim access is required for this witness. */
    mfc0    $t0,$9
    lw      $t1,0($a0)
    xori    $t2,$t1,0x5e37
    mfc0    $v1,$9
    lw      $t3,16($s2)
    mfc0    $t4,$9
    sw      $t0,STORE_START($s1)
    sw      $v1,STORE_END($s1)
    sw      $v1,FIRST_STORE($s1)
    sw      $t3,END_BEAM($s1)
    sw      $t4,END_BEAM_COUNT($s1)
    sw      $t1,ALIAS_START($s1)
    sw      $t2,ALIAS_END($s1)
    move    $v0,$zero

.Lreturn:
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
.Lwarm_end:
    .end accu_dcache_zero_scale_load
