#include "mixed_byte_stream_layout.h"
#include "cache_fill_step.inc"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.mixed_byte_stream_image,"a",@progbits
    .balign 32
    .globl mvb_image, mvb_step, mvb_word_pad, mvb_word_step, mvb_end
mvb_image:
    /* a0 is the uncached live block and a1 is the installed code base.
       Keep the caller's stack out of the preparation and timed path. */
    sd      $s0,MVB_SAVE($a0)
    sd      $s1,MVB_SAVE+8($a0)
    sd      $s2,MVB_SAVE+16($a0)
    sd      $s3,MVB_SAVE+24($a0)
    sd      $s4,MVB_SAVE+32($a0)
    sd      $s5,MVB_SAVE+40($a0)
    sd      $s6,MVB_SAVE+48($a0)
    sd      $s7,MVB_SAVE+56($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,MVB_TAG_SAVE($a0)
    sw      $t1,MVB_TAG_SAVE+4($a0)
    move    $t0,$a1
    addiu   $t1,$a1,mvb_end-mvb_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    addiu   $s5,$a1,.Lgate_pad-mvb_image+20
    lw      $a2,MVB_LIMIT($a0)
    lw      $s4,MVB_ORIGIN($a0)
    lw      $a3,MVB_PHASE($a0)

    /* Fill the four indices with the selected aliases. CACHE 0x19
       publishes each clean victim's mark and leaves the line resident. */
    lui     $a1,MVB_TARGET >> 16
    .irp offset,0,16,32,48
    cache   0x01,\offset($a1)
    .endr
    sync
    addiu   $t1,$a0,MVB_VICTIMS
    addiu   $t2,$t1,MVB_LINES*MVB_VICTIM_SIZE
2:  lw      $t0,0($t1)
    lw      $t3,4($t1)
    beqz    $t0,3f
     lw     $t4,8($t1)
    sw      $t3,0($t0)
    bnez    $t4,3f
     nop
    cache   0x19,0($t0)
3:  addiu   $t1,$t1,MVB_VICTIM_SIZE
    bne     $t1,$t2,2b
     nop

    .macro tag dst,offset
    cache   0x05,\offset($a1)
    nop
    nop
    mfc0    \dst,$28
    .endm
    .irp offset,0,16,32,48
    tag     $t0,\offset
    sw      $t0,MVB_PRE+\offset/4($a0)
    .endr
    sync

    /* Hit Writeback D leaves PState at 0xc0. The two backing streams
       identify which prepared marks have already been published. */
    li      $t0,MVB_NEAR | 0xa0000000
    li      $t1,MVB_FAR | 0xa0000000
    .irp offset,0,16,32,48
    lw      $t2,\offset($t0)
    lw      $t3,\offset($t1)
    sw      $t2,MVB_VICTIM_BAK+\offset/4($a0)
    sw      $t3,MVB_VICTIM_BAK+16+\offset/4($a0)
    .endr
    sync

    /* Use the shared read-only BANK poll. Refresh remains enabled.
       Wait into the quiet part of the bank interval before the single
       uncached primer and opening gate, with all operands preloaded. */
    sru_refresh_poll
    beqz    $v1,.Ltimeout
     move   $s0,$v0
    move    $s1,$t7
4:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    sltiu   $t0,$t0,MVB_BANK_AGE
    bnez    $t0,4b
     nop
    lui     $t0,0xa470
    lw      $s2,16($t0)
    lui     $t0,MVB_PRIME >> 16
    ori     $t0,$t0,MVB_PRIME & 0xffff
    lw      $s3,0($t0)
    or      $s3,$s3,$zero
    move    $t9,$s5
    accu_count_phase_jump $s4
.Lgate_pad:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    /* Start and stop brackets resolve the half-rate Count stamps
       (VR4300 User's Manual §6.3.3). Every prefix ends at the same
       fall-through, immediately after its final branch-delay store. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    b       mvb_step
     nop

mvb_word_pad:
    .rept MVB_SW_PAD
    nop
    .endr
mvb_step:
    accu_cache_fill_step 1,sb,$a1,$a2,$t0,mvb_step
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    /* Time the issue prefix before SYNC. Then snapshot the four tags
       in registers and time a separate index writeback drain. */
    sync
    mfc0    $s5,$9
    lui     $a1,MVB_TARGET >> 16
    tag     $s4,0
    tag     $s6,16
    tag     $s7,32
    tag     $v1,48
    mfc0    $v0,$9
    .irp offset,0,16,32,48
    cache   0x01,\offset($a1)
    .endr
    sync
    mfc0    $a2,$9
    lui     $t0,0xa470
    lw      $t1,16($t0)
    sw      $s0,MVB_EDGE($a0)
    sw      $s1,MVB_EDGE+4($a0)
    sw      $s2,MVB_RI($a0)
    sw      $t1,MVB_RI+4($a0)
    sw      $s3,MVB_PRIMED($a0)
    sw      $t3,MVB_STAMP($a0)
    sw      $t4,MVB_STAMP+4($a0)
    sw      $t5,MVB_STAMP+8($a0)
    sw      $t6,MVB_STAMP+12($a0)
    sw      $t7,MVB_STAMP+16($a0)
    sw      $t8,MVB_STAMP+20($a0)
    sw      $s5,MVB_SYNC($a0)
    sw      $s4,MVB_POST($a0)
    sw      $s6,MVB_POST+4($a0)
    sw      $s7,MVB_POST+8($a0)
    sw      $v1,MVB_POST+12($a0)
    sw      $v0,MVB_DRAIN($a0)
    sw      $a2,MVB_DRAIN+4($a0)
    b       .Lreturn
     move   $v0,$zero
.Ltimeout:
    /* No timed store has run. Retire any staged dirty victims. */
    .irp offset,0,16,32,48
    cache   0x01,\offset($a1)
    .endr
    sync
    ori     $v0,$zero,1
.Lreturn:
    lw      $t0,MVB_TAG_SAVE($a0)
    lw      $t1,MVB_TAG_SAVE+4($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,MVB_SAVE($a0)
    ld      $s1,MVB_SAVE+8($a0)
    ld      $s2,MVB_SAVE+16($a0)
    ld      $s3,MVB_SAVE+24($a0)
    ld      $s4,MVB_SAVE+32($a0)
    ld      $s5,MVB_SAVE+40($a0)
    ld      $s6,MVB_SAVE+48($a0)
    ld      $s7,MVB_SAVE+56($a0)
    jr      $ra
     nop

    /* Copy these four words over the byte step for the SW control.
       The padding makes consecutive miss issues 64 slots apart. */
mvb_word_step:
    accu_cache_fill_step 16,sw,$a1,$a2,$t0,mvb_word_pad
    .balign 32
mvb_end:
    .set pop
