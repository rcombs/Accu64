#include "vi_compare_sample_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_compare_sample_image,"a",@progbits
    .macro observer name,cadence=0
    .balign 32
    .globl \name
\name:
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
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    bal     1f
     lui    $s3,0xa440
1:  addiu   $t0,$ra,.Lwarm\@-1b
    addiu   $t1,$ra,.Lwarm_end\@-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    .balign 32
.Lwarm\@:
    lw      $s4,VCS_MASK($s0)
    lw      $s5,VCS_EXPECT($s0)
    lw      $s7,VCS_SINGLE($s0)
    bal     .Lanchor\@
     nop
    beqz    $v0,.Lreturn\@
     nop
    sw      $t4,VCS_ANCHOR_EDGE+0($s0)
    sw      $t2,VCS_ANCHOR_EDGE+4($s0)
    sw      $t5,VCS_ANCHOR_EDGE+8($s0)
    sw      $t6,VCS_ANCHOR_EDGE+12($s0)
    sw      $t3,VCS_ANCHOR_EDGE+16($s0)
    sw      $t7,VCS_ANCHOR_EDGE+20($s0)
    subu    $t0,$t7,$t4
    srl     $t0,$t0,1
    addu    $t0,$t0,$t4
    addu    $t0,$t0,$s1
    sw      $t0,VCS_GATE($s0)
    addiu   $s6,$t0,VCS_POLL_BUDGET
    move    $a0,$zero
    move    $a1,$zero
    move    $a2,$zero
    move    $a3,$zero
    .if \cadence
    lw      $t8,VRC_SHIFT($s0)
    lw      $a1,VRC_OLD($s0)
    bal     1f
     sll    $t8,$t8,2
1:  addiu   $t2,$ra,.Lslide_end\@-1b
    subu    $t2,$t2,$t8
    .endif
1:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,1b
     nop
    .if \cadence
    jr      $t2
     sltiu  $t9,$s7,2
    .rept 7
    nop
    .endr
.Lslide_end\@:
    beqz    $t9,.Ltrain\@
     nop
    .else
    b       .Lpoll\@
     nop
    .endif

    .org \name+VCS_BODY-4
.Lpoll\@:
    mfc0    $t3,$9
.Lobserver\@:
    lw      $t4,0($s2)
    and     $t5,$t4,$s4
    mfc0    $t6,$9
    .if \cadence
    and     $t5,$t4,$s4
    .else
    xor     $t5,$t5,$s5
    .endif
    addiu   $a3,$a3,1
    .if \cadence
    beq     $t5,$s5,.Ldone\@
    .else
    beqz    $t5,.Ldone\@
    .endif
     subu   $t7,$t6,$s6
    bnez    $s7,.Ldone\@
     nop
    bgez    $t7,.Ldone\@
     nop
    move    $a0,$t3
    move    $a1,$t4
    b       .Lpoll\@
     move   $a2,$t6
.Ldone\@:
    .if \cadence
    xor     $t5,$t5,$s5
    .endif
    sltiu   $t8,$t5,1
    sw      $a0,VCS_LAST+0($s0)
    sw      $a1,VCS_LAST+4($s0)
    sw      $a2,VCS_LAST+8($s0)
    sw      $t3,VCS_FIRST+0($s0)
    sw      $t4,VCS_FIRST+4($s0)
    sw      $t6,VCS_FIRST+8($s0)
    sw      $a3,VCS_POLLS($s0)
    sw      $t8,VCS_POSITIVE($s0)
    ori     $v0,$zero,1
    sw      $v0,VCS_COMPLETE($s0)
.Lreturn\@:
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

    /* The line-190 read is outside the measured compare aperture. */
.Lanchor\@:
    lui     $t1,0x28
    mfc0    $t0,$9
    mfc0    $t4,$9
    lw      $t2,16($s3)
    mfc0    $t5,$9
1:  mfc0    $t6,$9
    lw      $t3,16($s3)
    mfc0    $t7,$9
    andi    $t8,$t2,0x3fe
    xori    $t8,$t8,VCS_ANCHOR-2
    andi    $t9,$t3,0x3fe
    xori    $t9,$t9,VCS_ANCHOR
    or      $t8,$t8,$t9
    beqz    $t8,2f
     subu   $t9,$t7,$t0
    move    $t2,$t3
    move    $t4,$t6
    sltu    $t9,$t9,$t1
    bnez    $t9,1b
     move   $t5,$t7
    jr      $ra
     move   $v0,$zero
2:  jr      $ra
     ori    $v0,$zero,1
    .if \cadence
    /* Match the HVR .Ledge loop. Spend its deadline delay slot on the
       poll counter and replace the deadline test with a poll budget. */
    .balign 32
.Ltrain\@:
    move    $s7,$a1
    ori     $a3,$zero,1
    mfc0    $t4,$9
    lw      $t2,0($s2)
    mfc0    $t5,$9
    move    $s1,$t4
    move    $a0,$t2
    move    $s6,$t5
1:  mfc0    $t6,$9
    lw      $t3,0($s2)
    mfc0    $t7,$9
    and     $t8,$t2,$s4
    xor     $t8,$t8,$s7
    and     $t9,$t3,$s4
    xor     $t9,$t9,$s5
    or      $t8,$t8,$t9
    beqz    $t8,2f
     addiu  $a3,$a3,1
    move    $t2,$t3
    move    $t4,$t6
    sltiu   $t9,$a3,VRC_MAX_POLLS
    bnez    $t9,1b
     move   $t5,$t7
    b       3f
     move   $v0,$zero
2:  ori     $v0,$zero,1
3:  sw      $s1,VRC_INITIAL+0($s0)
    sw      $a0,VRC_INITIAL+4($s0)
    sw      $s6,VRC_INITIAL+8($s0)
    sw      $t4,VCS_LAST+0($s0)
    sw      $t2,VCS_LAST+4($s0)
    sw      $t5,VCS_LAST+8($s0)
    sw      $t6,VCS_FIRST+0($s0)
    sw      $t3,VCS_FIRST+4($s0)
    sw      $t7,VCS_FIRST+8($s0)
    sw      $a3,VCS_POLLS($s0)
    sw      $v0,VCS_POSITIVE($s0)
    b       .Lreturn\@
     sw     $v0,VCS_COMPLETE($s0)
    .endif
    .balign 32
.Lwarm_end\@:
    .if \cadence
    .org \name+VRC_BYTES
    .else
    .org \name+VCS_BYTES
    .endif
    .endm

    observer accu_vi_compare_sample_image

    .globl accu_vi_compare_sample_opcodes
accu_vi_compare_sample_opcodes:
    mfc0    $t4,$13
    lw      $t4,0($s2)
    observer accu_vi_register_cadence_image,1

    /* Replace only the two words after LW. The mask at +12 and all
       subsequent branch slots are identical across the three arms. */
    .globl accu_vi_register_cadence_closes
accu_vi_register_cadence_closes:
    and     $t5,$t4,$s4
    mfc0    $t6,$9
    and     $t5,$s5,$s4
    mfc0    $t6,$9
    mfc0    $t6,$9
    and     $t5,$s5,$s4
    .set pop
