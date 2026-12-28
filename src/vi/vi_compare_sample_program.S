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

#include "vi_control_pair_layout.h"
#include "contention/mi_mask_context_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .balign 32
    .macro vcp_runner name, first, last, context=0
    .globl \name
\name:
    /* Fixed scratch stack and I-cache span. The caller has installed the
       appropriate body before this entry warms the instructions. */
    move    $t0,$sp
    addiu   $sp,$a0,VCP_STACK_TOP-80
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    move    $s1,$a2
    move    $t0,$a1
    addiu   $t1,$a1,VCP_BODY_SLOT+VCP_BODY_BYTES+32
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,VCP_SAVED_TAGS($s0)
    sw      $t1,VCP_SAVED_TAGS+4($s0)
    lw      $s7,VCP_CLOCK_TAG($s0)
    lw      $t0,VCP_COLD($s0)
    beqz    $t0,2f
     nop
    cache   0x00,0($s7)
2:  cache   0x04,0($s7)
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,VCP_TAGS($s0)
    lw      $s5,VCP_SINK($s0)
    .if \context
    /* Context SW uses a resident clean line in every arm. The fixed
       stack, launch record and sink occupy distinct D-cache indices. */
    lw      $t0,0($s5)
    cache   0x05,0($s5)
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,MIM_DATA_TAGS($s0)
    .endif
    lw      $a3,VCP_REQUESTED($s0)
    li      $s6,VCP_STORE_DATA
    li      $s2,VCP_MARKER
    move    $s3,$s2
    addiu   $t9,$a1,.Lvcp_pad\@-\name+20

    /* Align to a fresh ordinary half-line. Keep its last-old/first-new
       Count bracket and all live values in registers through the body. */
    lui     $t3,0xa440
    mfc0    $t4,$9
    mfc0    $a0,$9
    lw      $t5,16($t3)
    lui     $t0,0x0018
    addu    $t4,$t4,$t0
3:  mfc0    $t6,$9
    lw      $t7,16($t3)
    mfc0    $a1,$9
    addiu   $t0,$t5,2
    xor     $t0,$t0,$t7
    sltiu   $t1,$t7,\first
    or      $t0,$t0,$t1
    sltiu   $t1,$t7,\last+1
    xori    $t1,$t1,1
    or      $t0,$t0,$t1
    beqz    $t0,4f
     subu   $t2,$a1,$t4
    bgez    $t2,.Lvcp_fail\@
     move   $t5,$t7
    b       3b
     move   $a0,$t6
4:  move    $a2,$t7
    mfc0    $t0,$9
5:  subu    $t0,$t0,$a1
    sltiu   $t0,$t0,VCP_AGE
    bnez    $t0,5b
     mfc0   $t0,$9
    accu_count_phase_jump
.Lvcp_pad\@:
    .rept 5
    nop
    .endr
    jalr    $s1
     nop

    /* Keep every observation and store outside the timed window. */
    sw      $s4,VCP_PRE_BURST($s0)
    sw      $t6,VCP_OPEN($s0)
    sw      $t7,VCP_OPEN+4($s0)
    sw      $t8,VCP_OPEN+8($s0)
    sw      $t0,VCP_CLOSE($s0)
    sw      $t1,VCP_CLOSE+4($s0)
    sw      $t2,VCP_CLOSE+8($s0)
    sw      $s2,VCP_VALUES($s0)
    sw      $s3,VCP_VALUES+4($s0)
    sw      $a0,VCP_EDGE($s0)
    sw      $a1,VCP_EDGE+4($s0)
    sw      $a2,VCP_BEAM($s0)
    lui     $t3,0xa440
    lw      $t3,16($t3)
    sw      $t3,VCP_BEAM+4($s0)
    cache   0x04,0($s7)
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,VCP_TAGS+4($s0)
    .if \context
    cache   0x05,0($s5)
    nop
    nop
    mfc0    $t0,$28
    nop
    sw      $t0,MIM_DATA_TAGS+4($s0)
    lw      $t0,0($s5)
    sw      $t0,MIM_CONTEXT_WORD($s0)
    lui     $t1,0x2000
    or      $t1,$s5,$t1
    lw      $t0,0($t1)
    sw      $t0,MIM_BACKING_WORD($s0)
    .endif
    b       .Lvcp_done\@
     move   $v0,$zero
.Lvcp_fail\@:
    ori     $v0,$zero,1
.Lvcp_done\@:
    lw      $t0,VCP_SAVED_TAGS($s0)
    lw      $t1,VCP_SAVED_TAGS+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0
    .org \name+VCP_RUN_BYTES
    .endm

    vcp_runner vcp_image,VCP_FIRST_LINE,VCP_LAST_LINE

    /* The triplets resolve both halves of the Count interval
       (VR4300 User's Manual §6.3.3). Section 12.5.4 specifies uncached
       word access, and the VI return times are observed on N64.
       For adjacent reads the exact Count/LUI/LW/LW/Count sequence
       occupies one line in the aligned arm. */
    .macro vcp_template name,gap
    .globl \name
\name:
    nop
    nop
    mfc0    $s4,$9
    .rept 5
    nop
    .endr
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
    .org \name+VCP_BODY_OPEN
    mfc0    $t8,$9
    lui     $t5,0xa440
    nop
    .rept \gap
    nop
    .endr
    nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    jr      $ra
     nop
    .org \name+VCP_BODY_BYTES
    .endm

    vcp_template vcp_adjacent,0
    vcp_template vcp_gap_one,1
    vcp_template vcp_gap_four,4

    .globl vcp_load_words, vcp_store_words
vcp_load_words:
    nop
    lw      $s2,16($t5)
    lw      $s2,0($t5)
    lw      $s2,8($t5)
    nop
    lw      $s3,16($t5)
    lw      $s3,0($t5)
    lw      $s3,8($t5)
vcp_store_words:
    sw      $s6,0($s5)
    sw      $s6,4($s5)
    sw      $s6,8($s5)
    sw      $s6,12($s5)

    .balign 32
    vcp_runner mim_image,MIM_FIRST_LINE,MIM_LAST_LINE,1

    /* Count triples use the same 3/5 and 3/3 scaffolds as VCP1.
       VR4300 UM §§4.6.5 and 12.5.4 distinguish load-use interlocking
       from the external read. MI mask writes are set/clear commands,
       so the zero command in the posted arm changes no enable bits. */
    .balign 32
    .globl mim_body, mim_opcodes
mim_body:
    lui     $t5,0xa430
    mfc0    $s4,$9
    .org mim_body+0x20
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .rept 4
    nop
    .endr
    .org mim_body+VCP_BODY_OPEN
    mfc0    $t8,$9
    nop                           /* Optional zero command. */
    nop                           /* First load. */
    move    $s3,$s6               /* Independent register use. */
    bnez    $s6,1f
     nop
1:  mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    jr      $ra
     nop
    .org mim_body+VCP_BODY_BYTES

mim_opcodes:
    nop
    lw      $s2,4($t5)
    lw      $s2,8($t5)
    lw      $s2,12($t5)
    move    $s3,$s2
    sw      $zero,12($t5)
    bnez    $s6,2f
     nop                        /* Patched with the context store. */
    xori    $s3,$s3,1           /* Witness for a missed taken branch. */
2:  sw      $s2,0($s5)
    sw      $s6,0($s5)
    lw      $s3,12($t5)
    .set pop

#include "vi_posted_train_program.inc"
#include "contention/rcp_mixed_posting_program.inc"
#include "vi_posted_ifetch_program.inc"
#include "icache/posted_store_widths_program.inc"
#include "pi/cart_issuer_posting_program.inc"

#include "pi/cart_fetch_cursor_program.inc"
#include "pi/cart_data_store_program.inc"
#include "pi/cart_vi_store_program.inc"
#include "pi/cart_sp_turn_gap_program.inc"
