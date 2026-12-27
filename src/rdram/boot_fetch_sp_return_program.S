#include "boot_fetch_sp_return_layout.h"
#include "boot_fetch_layout.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.boot_fetch_sp_return,"a",@progbits

    .macro count_triplet first, middle, last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro save_triplet base, first, middle, last
    sw      \first,\base($s0)
    sw      \middle,\base+4($s0)
    sw      \last,\base+8($s0)
    .endm

    .macro load_i_tag target, into
    cache   0x04,0(\target)
    nop
    nop
    mfc0    \into,$28
    nop
    .endm

    .balign 32
    .globl bsr_sampler, bsr_sampler_end, bsr_launch_store
bsr_sampler:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $s8,72($sp)
    sd      $gp,80($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,88($sp)
    sw      $t1,92($sp)
    move    $s0,$a0
    move    $s1,$a2                    /* Guarded DPC origin. */
    lw      $t0,BSR_SLOTS($s0)
    lw      $t1,BSR_COLD($s0)
    lw      $k0,BSR_BYTES($s0)
    lw      $a3,BSR_PHASE($s0)
    addiu   $a3,$a3,-BSR_GATE_CLOCKS
    addiu   $k0,$k0,-1
    sll     $t0,$t0,2
    addiu   $gp,$a1,.Ljump-bsr_sampler
    subu    $gp,$gp,$t0
    addiu   $s2,$a1,.Llaunch-bsr_sampler
    addiu   $t9,$a1,bsr_sampler_end-bsr_sampler
    li      $s7,BSR_TARGET
    lui     $s8,0xa404
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    cache   0x14,0($s7)
    cache   0x14,32($s7)
    cache   0x14,64($s7)
    beqz    $t1,2f
     nop
    cache   0x10,0($s7)
2:  load_i_tag $s7,$t0
    sw      $t0,BSR_TAG_BEFORE($s0)
    addiu   $t1,$s7,32
    load_i_tag $t1,$t0
    sw      $t0,BSR_NEIGHBOR_BEFORE($s0)
    sync
    sru_refresh_poll 2048,0
    beqz    $v1,.Lreturn
     nop
    sw      $v0,BSR_EDGE($s0)
    sw      $t7,BSR_EDGE+4($s0)
    lw      $t0,16($t9)
    sw      $t0,BSR_RI_BEFORE($s0)
    addiu   $t8,$t7,BSR_BANK_LEAD
    addiu   $t6,$t7,BSR_PRIME_LEAD
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,3b
     nop

    /* Prime the exact two pages after the last packet store. Keep
       the witnesses in registers across launch and completion. */
    li      $t0,(BSR_DEST | 0x20000000)
    li      $t1,(BSR_TARGET | 0x20000000)
    lw      $s3,0($t0)
    lw      $s4,0($t1)
    sync
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,3b
     nop
    move    $t9,$s2
    accu_count_phase_jump $s1

    .rept 5
    nop
    .endr
    b       .Llaunch
     nop
.Llaunch:
    count_triplet $s1,$s2,$s5
bsr_launch_store:
    sw      $k0,12($s8)
    jr      $gp
     nop
    .rept BSR_SLED_CLOCKS
    nop
    .endr
.Ljump:
    count_triplet $s6,$t0,$t1
    jalr    $s7
     nop

    /* Target returns its first-instruction stamps in v0, v1, a3.
       Sample only BUSY through completion. The cursor is collected
       after the first idle bracket. */
    mfc0    $a0,$9
    lw      $a1,24($s8)
    or      $a1,$a1,$zero
    mfc0    $a2,$9
    move    $t6,$zero
    move    $t7,$zero
    move    $t8,$a0
    beqz    $a1,5f
     move   $t9,$a2
    move    $t6,$a0
    move    $t7,$a2
    addiu   $gp,$a0,512
4:  mfc0    $t8,$9
    lw      $k1,24($s8)
    or      $k1,$k1,$zero
    mfc0    $t9,$9
    beqz    $k1,5f
     subu   $k0,$t9,$gp
    move    $t6,$t8
    bltz    $k0,4b
     move   $t7,$t9
    move    $t8,$zero
    move    $t9,$zero
5:  mfc0    $t3,$9
    lw      $t4,4($s8)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    mfc0    $k0,$9
    lui     $k1,0xa470
    lw      $k1,16($k1)
    save_triplet BSR_LAUNCH,$s1,$s2,$s5
    save_triplet BSR_JUMP,$s6,$t0,$t1
    save_triplet BSR_LAND,$v0,$v1,$a3
    save_triplet BSR_FIRST_BUSY,$a0,$a1,$a2
    save_triplet BSR_CURSOR,$t3,$t4,$t5
    sw      $t6,BSR_LAST_BUSY($s0)
    sw      $t7,BSR_LAST_BUSY+4($s0)
    sw      $t8,BSR_IDLE($s0)
    sw      $t9,BSR_IDLE+4($s0)
    sw      $k0,BSR_END_COUNT($s0)
    sw      $k1,BSR_RI_AFTER($s0)
    sw      $s3,BSR_PRIME($s0)
    sw      $s4,BSR_PRIME+4($s0)
    load_i_tag $s7,$t0
    sw      $t0,BSR_TAG_AFTER($s0)
    addiu   $t1,$s7,32
    load_i_tag $t1,$t0
    sw      $t0,BSR_NEIGHBOR_AFTER($s0)
.Lreturn:
    lw      $t0,88($sp)
    lw      $t1,92($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $s8,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
bsr_sampler_end:

    .globl bsr_target, bsr_target_end
bsr_target:
    count_triplet $v0,$v1,$a3
    jr      $ra
     nop
    .space BCF_TARGET_BYTES-(.-bsr_target),0
bsr_target_end:
