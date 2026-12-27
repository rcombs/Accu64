#include "boot_fetch_layout.h"

    .pushsection .rodata.boot_fetch_phase,"a",@progbits
    .macro bcf_open first, second, third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro bcf_tag op, address, dest
    cache   \op,0(\address)
    nop
    nop
    mfc0    \dest,$28
    nop
    .endm

    .balign 32
    .globl bcf_sampler
bcf_sampler:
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
    sd      $gp,80($sp)
    sd      $s8,88($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    addiu   $t9,$a1,BCF_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    li      $gp,BCF_TARGET
    cache   0x14,0($gp)
    cache   0x14,32($gp)
    cache   0x14,64($gp)
    li      $t7,BCF_RAM_DEPART
    cache   0x14,0($t7)
    lw      $t0,BCF_COLD($s0)
    beqz    $t0,2f
     nop
    cache   0x10,0($gp)
2:  bcf_tag 0x04,$gp,$t0
    sw      $t0,BCF_I_BEFORE($s0)
    li      $a2,RCS_DATA
    /* Empty the set even if unrelated startup code left a congruent
       dirty line. Any writeback completes before the BANK observations. */
    cache   0x01,0($a2)
    bcf_tag 0x05,$a2,$t0
    sw      $t0,RCD_TAG_BEFORE($s0)

    li      $s1,0xa4700010
    lw      $s2,BCF_DEPART($s0)
    lw      $s3,RCD_BANK($s0)
    lw      $s4,RCD_OFFSET($s0)
    lw      $s5,RCD_PRIME_PORT($s0)
    lw      $a0,RCD_ORIGIN($s0)
    lw      $a3,RCD_PHASE($s0)
    lw      $s7,RCD_SLOT_VALUE($s0)
    sync
    mfc0    $k0,$9
    lw      $k1,0($s1)
    bal     .Lbcf_edge
     nop
.Lbcf_align:
    bal     .Lbcf_edge
     nop
    lui     $t7,1
    and     $t7,$t1,$t7
    bne     $t7,$s3,.Lbcf_align
     nop
    record  RCD_PRE
    bal     .Lbcf_edge
     nop
    record  RCD_PRE+12
    bal     .Lbcf_edge
     nop
    record  RCD_PRE+24
    bal     .Lbcf_edge
     nop
    record  RCD_PRE+36
    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $t2,$t2,$t0
    addu    $s6,$t2,$s7
    addiu   $t8,$s6,-BCF_PRIME_LEAD
    sw      $s6,RCD_EDGE($s0)
    addu    $s7,$s7,$s6
    addiu   $s7,$s7,RCS_CONFIRM_AGE
    move    $s8,$zero
    lw      $t0,BCF_RECOVERY($s0)
    beqz    $t0,.Lbcf_prime
     nop

    /* Evict dirty RDRAM rows as in RRG1, then witness the clean
       mask before the same-page prime. Keep the witness in $s8. */
    li      $t0,0xa0004000
    li      $t1,0xa0804000
    lui     $t2,0x0010
1:  lw      $zero,0($t0)
    lw      $zero,0x800($t0)
    addu    $t0,$t0,$t2
    bne     $t0,$t1,1b
     nop
    li      $t0,RRG_STATUS
    lw      $s8,0($t0)
.Lbcf_prime:
    sync

    /* Last data request before the jump. Its dependent OR makes the
       closing Count a return sample. The gate and both departures
       do no further data access or sample stores. */
    gate    $t8,$t0
    mfc0    $s3,$9
    lw      $a1,0($s5)
    or      $a1,$a1,$zero
    mfc0    $s5,$9
    addiu   $s4,$s4,-9
    sra     $t8,$s4,1
    addu    $t8,$t8,$s6
    andi    $v1,$s4,1
    subu    $t7,$t8,$a0
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    sll     $t7,$t7,1
    addu    $t7,$t7,$v1
    addiu   $t7,$t7,3
    reduce  6
    subu    $t7,$a3,$t7
    addiu   $t7,$t7,6
    reduce  6
    addu    $v1,$v1,$t7
    srl     $v0,$v1,1
    addu    $v0,$v0,$t8
    andi    $v1,$v1,1
    bal     .Lbcf_exact
     nop
    bcf_open $t0,$t1,$t2
    jalr    $s2
     nop

    /* The target leaves all three triplets live. Observe two BANK
       confirmations before writing the trace or reading cache tags. */
    sync
    addiu   $t7,$s6,RCS_CONFIRM_AGE
    gate    $t7,$t9
    mfc0    $k0,$9
    lw      $k1,0($s1)
    mfc0    $t8,$9
    gate    $s7,$t9
    mfc0    $t7,$9
    lw      $t9,0($s1)
    mfc0    $a0,$9
    record  RCD_STAMP
    sw      $t4,RCD_STAMP+12($s0)
    sw      $t5,RCD_STAMP+16($s0)
    sw      $t6,RCD_STAMP+20($s0)
    sw      $v0,BCF_LAND($s0)
    sw      $v1,BCF_LAND+4($s0)
    sw      $a3,BCF_LAND+8($s0)
    sw      $s8,BCF_MASK($s0)
    sw      $s3,RCD_PRIME($s0)
    sw      $a1,RCD_PRIME+4($s0)
    sw      $s5,RCD_PRIME+8($s0)
    sw      $a1,RCD_VALUE($s0)
    sw      $k0,RCD_CONFIRM($s0)
    sw      $k1,RCD_CONFIRM+4($s0)
    sw      $t8,RCD_CONFIRM+8($s0)
    sw      $t7,RCD_CONFIRM+12($s0)
    sw      $t9,RCD_CONFIRM+16($s0)
    sw      $a0,RCD_CONFIRM+20($s0)
    bcf_tag 0x04,$gp,$t0
    sw      $t0,BCF_I_AFTER($s0)
    bcf_tag 0x05,$a2,$t0
    sw      $t0,RCD_TAG_AFTER($s0)

    move    $k0,$t7
    move    $k1,$t9
    bal     .Lbcf_edge
     nop
    record  RCD_POST
    bal     .Lbcf_edge
     nop
    record  RCD_POST+12
    bal     .Lbcf_edge
     nop
    record  RCD_POST+24
    li      $t0,1
    sw      $t0,RCD_STAGE($s0)
.Lbcf_return:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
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
    ld      $gp,80($sp)
    ld      $s8,88($sp)
    jr      $ra
     addiu  $sp,$sp,96

    /* Same exact register delay as the ROS1 issue gate. */
.Lbcf_exact:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$v1
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lbcf_return
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
    rcs_edge .Lbcf_edge,.Lbcf_return
    .org bcf_sampler+BCF_BYTES

    .balign 32
    .macro bcf_landing name, tail
    .globl \name
\name:
    /* First instruction at the landing PC. Only this 32-byte line is
       cold in the miss control. The second and third stay resident.
       VR4300 User's Manual §§6.3.3, 11.3.2–3. */
    bcf_open $v0,$v1,$a3
    .org \name+4*BCF_SW_WORD
    sw      $a1,0($a2)
    .rept \tail
    nop
    .endr
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    jr      $ra
     nop
    .org \name+BCF_TARGET_BYTES
    .endm
    bcf_landing bcf_target,0
    bcf_landing bcf_recovery_target,BCF_SW_SHIFT
    .globl bcf_depart
bcf_depart:
    jr      $gp
     nop
    .org bcf_depart+BCF_DEPART_BYTES
    .popsection
