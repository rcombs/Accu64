#define ZERO_FIRST_STORE
#include "../tests/dcache_zero_phase/layout.h"

    .set noreorder
    .section .text.accu_dcache_zero_scale_ring,"ax",@progbits
    .balign 32
    .globl accu_dcache_zero_scale_ring
    .ent accu_dcache_zero_scale_ring
accu_dcache_zero_scale_ring:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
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
    move    $s0,$a0

    la      $t0,.Llaunch
    la      $t1,.Lring_warm_end
.Lring_warm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lring_warm
     nop
    sync

    la      $a2,.Lring_load
    beqz    $a3,.Llaunch
     nop
    la      $a2,.Lring_sham

#include "dcache_zero_phase_launch.inc"
.Lring_await:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lring_await
     nop
    jr      $a2
     nop

    /* #960's dependent one-word traversal, unrolled here to take
     * sparse register-only timestamps. The sham computes every
     * next pointer, including the wrap, in the same issue slot. */
    .macro ring_step sham, increment=LINE_BYTES
    .if \sham
    addiu   $a0,$a0,\increment
    .else
    lw      $a0,0($a0)
    .endif
    .endm

    .macro ring_body sham
    mfc0    $t0,$9
    ring_step \sham
    move    $t6,$a0
    mfc0    $v1,$9
    .rept PREFIX_LINES-1
    ring_step \sham
    .endr
    move    $t7,$a0
    mfc0    $t1,$9
    .rept WINDOW_BYTES/LINE_BYTES-PREFIX_LINES-1
    ring_step \sham
    .endr
    ring_step \sham,(LINE_BYTES-WINDOW_BYTES)
    move    $t8,$a0
    mfc0    $t2,$9
    b       .Lring_capture
     nop
    .endm

    .balign 32
.Lring_load:
    ring_body 0
    .balign 32
.Lring_sham:
    ring_body 1

.Lring_capture:
    lw      $t3,16($s2)
    mfc0    $t4,$9
    sw      $t0,STORE_START($s1)
    sw      $v1,FIRST_STORE($s1)
    sw      $t1,FIRST_EIGHT($s1)
    sw      $t2,STORE_END($s1)
    sw      $t3,END_BEAM($s1)
    sw      $t4,END_BEAM_COUNT($s1)
    /* These sample words carry pointer witnesses in the ring profile. */
    sw      $t6,ALIAS_START($s1)
    sw      $t7,ALIAS_END($s1)
    sw      $t8,TARGET_START($s1)
    sw      $s0,TARGET_END($s1)
    move    $v0,$zero

.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
.Lring_warm_end:
    .end accu_dcache_zero_scale_ring
