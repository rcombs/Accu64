#include "sp_parcel_refill_layout.h"
#include "sp_instruction_miss_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.129.sp_instruction_miss,"a",@progbits

    .macro sim_tag op, base, output
    cache   \op,0(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,\output($s0)
    .endm

    .balign 32
    .globl accu_sim_cpu, accu_sim_cpu_end, accu_sim_gate, accu_sim_release, accu_sim_sled_end
    .globl accu_sim_branch, accu_sim_return, accu_sim_target, accu_sim_target_end, accu_sim_load
accu_sim_cpu:
    sd      $s0,SIM_SAVED+0($a0)
    sd      $s1,SIM_SAVED+8($a0)
    sd      $s2,SIM_SAVED+16($a0)
    sd      $s3,SIM_SAVED+24($a0)
    sd      $s4,SIM_SAVED+32($a0)
    sd      $s5,SIM_SAVED+40($a0)
    sd      $s6,SIM_SAVED+48($a0)
    sd      $s7,SIM_SAVED+56($a0)
    sd      $ra,SIM_SAVED+64($a0)
    move    $s0,$a0
    addiu   $t0,$a1,SIM_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lw      $s1,SIM_ADDRESS($s0)
    lw      $s2,SIM_TARGET($s0)
    lw      $s3,SIM_ENTRY($s0)
    lw      $s4,SIM_D_SEED($s0)
    lw      $s5,SIM_I_SEED($s0)
    mfc0    $t1,$28
    mfc0    $t2,$29
    sw      $t1,SIM_SAVED_TAGS($s0)
    sw      $t2,SIM_SAVED_TAGS+4($s0)
    cache   0x14,0($s2)          /* Install the target first in every arm. */
    cache   0x14,32($s2)         /* Its sequential neighbor stays warm. */
    cache   0x14,0($s5)          /* Replace the target only in the conflict arm. */
    lw      $t0,0($s4)
    addiu   $t2,$s2,32
    sim_tag 0x04,$s2,SIM_TAGS
    sim_tag 0x04,$t2,SIM_TAGS+4
    sim_tag 0x05,$s4,SIM_TAGS+8

    lui     $t6,0xa440
    lui     $t7,0xa404
    mfc0    $t9,$9
    lui     $a3,%hi(PCR_FIELD_LIMIT)
    addiu   $a3,$a3,%lo(PCR_FIELD_LIMIT)
    lw      $t0,16($t6)
    move    $s6,$t9
.Lbeam:
    mfc0    $t1,$9
    lw      $t2,16($t6)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
    xori    $t4,$t4,PCR_LINE-2
    andi    $t5,$t2,0x3fe
    xori    $t5,$t5,PCR_LINE
    or      $t4,$t4,$t5
    beqz    $t4,.Lanchor
     subu   $t4,$t3,$t9
    sltu    $t4,$t4,$a3
    beqz    $t4,.Lbeam_fail
     move   $t0,$t2
    b       .Lbeam
     move   $s6,$t1
.Lbeam_fail:
    b       .Lrestore
     ori    $v0,$zero,1
.Lanchor:
    sw      $t0,SIM_EDGE($s0)
    sw      $t2,SIM_EDGE+4($s0)
    sw      $s6,SIM_EDGE+8($s0)
    sw      $t3,SIM_EDGE+12($s0)
accu_sim_gate:
    addiu   $t1,$t3,PCR_RELEASE_AGE
2:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,2b
     nop
    ori     $t0,$zero,1
accu_sim_release:
    sw      $t0,16($t7)
    sync
    mfc0    $s7,$9
    jr      $s3
     nop
    .balign 32
    .rept SIM_SLED_SLOTS
    nop
    .endr
accu_sim_sled_end:
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
accu_sim_branch:
    jalr    $s2
     nop
accu_sim_return:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9

    move    $t3,$zero
    move    $t4,$zero
3:  mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t5,$t2,0x400
    bnez    $t5,.Lpublish
     subu   $t5,$t1,$s7
    move    $t3,$t0
    sltiu   $t5,$t5,PCR_IRQ_LIMIT
    bnez    $t5,3b
     move   $t4,$t1

.Lpublish:
    sw      $s6,SIM_RELEASE($s0)
    sw      $s7,SIM_RELEASE+4($s0)
    sw      $a0,SIM_TIMES($s0)
    sw      $a1,SIM_TIMES+4($s0)
    sw      $v0,SIM_TIMES+8($s0)
    sw      $v1,SIM_TIMES+12($s0)
    sw      $t6,SIM_TIMES+16($s0)
    sw      $t7,SIM_TIMES+20($s0)
    sw      $a3,SIM_TIMES+24($s0)
    sw      $t9,SIM_TIMES+28($s0)
    sw      $t3,SIM_IRQ($s0)
    sw      $t4,SIM_IRQ+4($s0)
    sw      $t0,SIM_IRQ+8($s0)
    sw      $t1,SIM_IRQ+12($s0)
    sw      $t2,SIM_IRQ+16($s0)
    addiu   $t2,$s2,32
    sim_tag 0x04,$s2,SIM_TAGS+12
    sim_tag 0x04,$t2,SIM_TAGS+16
    sim_tag 0x05,$s4,SIM_TAGS+20
    .globl accu_sim_after_capture, accu_sim_restore
accu_sim_after_capture:
    move    $v0,$zero
accu_sim_restore:
.Lrestore:
    lw      $t1,SIM_SAVED_TAGS($s0)
    lw      $t2,SIM_SAVED_TAGS+4($s0)
    mtc0    $t1,$28
    mtc0    $t2,$29
    move    $a0,$s0
    ld      $s0,SIM_SAVED+0($a0)
    ld      $s1,SIM_SAVED+8($a0)
    ld      $s2,SIM_SAVED+16($a0)
    ld      $s3,SIM_SAVED+24($a0)
    ld      $s4,SIM_SAVED+32($a0)
    ld      $s5,SIM_SAVED+40($a0)
    ld      $s6,SIM_SAVED+48($a0)
    ld      $s7,SIM_SAVED+56($a0)
    ld      $ra,SIM_SAVED+64($a0)
    jr      $ra
     nop
    .globl accu_sim_spare
accu_sim_spare:
    .space SIM_CODE_BYTES - (. - accu_sim_cpu)
accu_sim_cpu_end:

    .balign 32
accu_sim_target:
    mfc0    $v0,$9              /* First instruction of the measured line. */
    nop
    nop
    mfc0    $v1,$9
accu_sim_load:
    lw      $a3,0($s1)
    addu    $a3,$a3,$zero
    jr      $ra
     ori    $t9,$zero,SIM_COOKIE
    .if . - accu_sim_target != 32
    .error "SIM1 target must fit one I-cache line"
    .endif
    .space 32                  /* Warm the same adjacent line in all arms. */
accu_sim_target_end:
    .section .rodata.accu64.after_scopes.final.132.sp_instruction_parcel_edge,"a",@progbits
    .balign 32
    .globl accu_sim_prior, accu_sim_prior_end
accu_sim_prior:
    /* Replace the last eight sled NOPs in the independent predecessor arms. */
    lw      $t8,SIM_PRIOR($s0)
    mfc0    $t4,$9
    lw      $t9,0($t8)
    addu    $t9,$t9,$zero
    mfc0    $t5,$9
    sw      $t4,SIM_PRIOR+4($s0)
    sw      $t5,SIM_PRIOR+8($s0)
    sw      $t9,SIM_PRIOR+12($s0)
accu_sim_prior_end:
    .if accu_sim_prior_end - accu_sim_prior != 4 * SIM_PRIOR_WORDS
    .error "SIM predecessor must occupy exactly eight sled slots"
    .endif
    .section .rodata.accu64.after_scopes.final.136.uncached_prior_row,"a",@progbits
    .balign 32
    .globl accu_upr_sled, accu_upr_sled_end, accu_upr_prime_lw, accu_upr_prior_lw, accu_upr_ori
accu_upr_sled:
    lw      $t8,SIM_PRIOR($s0)
    lui     $t0,0xa044
    mfc0    $s3,$9
accu_upr_prime_lw:
    lw      $a2,0x180($t0)       /* Select the physical priming page in this slot. */
    addu    $a2,$a2,$zero
    mfc0    $s5,$9
    nop
    nop

    nop
    mfc0    $t4,$9
accu_upr_prior_lw:
    lw      $t9,0($t8)           /* Same PC and brackets as SIE1. */
    addu    $t9,$t9,$zero
    mfc0    $t5,$9
    sw      $t4,SIM_PRIOR+4($s0)
    sw      $t5,SIM_PRIOR+8($s0)
    sw      $t9,SIM_PRIOR+12($s0)
accu_upr_sled_end:
    .if accu_upr_sled_end - accu_upr_sled != 4 * UPR_SLED_WORDS
    .error "UPR1 sequence must fit the final two sled lines"
    .endif

accu_upr_ori:
    ori     $t9,$zero,0x39a8

    .globl accu_upr_publish, accu_upr_publish_end
accu_upr_publish:
    sw      $s3,UPR_PRIME($s0)
    sw      $s5,UPR_PRIME+4($s0)
    sw      $a2,UPR_PRIME+8($s0)
    nop                         /* Installed branch to restore. */
     move   $v0,$zero
accu_upr_publish_end:
    .if accu_upr_publish_end - accu_upr_publish != 4 * UPR_PUBLISH_WORDS
    .error "UPR1 post-capture publisher size"
    .endif
    .set pop
