#include "horizontal_return_to_hit_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.load_store_spacing_image,"a",@progbits

    .macro rht_beam_read
    mfc0    $t3,$9
    lw      $t4,16($t2)
    mfc0    $t5,$9
    .endm

    .macro rht_dtags offset
    .irp addr,a0,a2
    cache   0x05,0($\addr)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    .ifc \addr,a0
    sw      $t6,\offset($a1)
    .else
    sw      $t6,\offset+4($a1)
    .endif
    .endr
    .endm

    .macro rht_worker name,end,pre=0,phased=0,replacement=0,refresh=0,incoming=0
    .balign 32
    .globl \name, \end
\name:
    sd      $s0,RHT_SAVE_REGS($a1)
    sd      $s1,RHT_SAVE_REGS+8($a1)
    sd      $s2,RHT_SAVE_REGS+16($a1)
    sd      $s3,RHT_SAVE_REGS+24($a1)
    sd      $s4,RHT_SAVE_REGS+32($a1)
    sd      $s5,RHT_SAVE_REGS+40($a1)
    sd      $s6,RHT_SAVE_REGS+48($a1)
    sd      $s7,RHT_SAVE_REGS+56($a1)
    sd      $fp,RHT_SAVE_REGS+64($a1)
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,RHT_SAVE_TAG($a1)
    sw      $t7,RHT_SAVE_TAG+4($a1)
    li      $t3,LRS_CODE
    .if \pre
    addiu   $t4,$t3,RPB_CODE_BYTES
    .elseif \incoming
    addiu   $t4,$t3,DHR_PHASE_CODE_BYTES
    .else
    addiu   $t4,$t3,LRS_CODE_BYTES
    .endif
    li      $t0,0x0fffffc0
    li      $t1,((LRS_CODE & 0x1ffff000) >> 4) | 0x80
    /* Refill any absent instruction line without reissuing memory
       requests for the already resident lines on every visit. */
1:  cache   0x04,0($t3)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    and     $t6,$t6,$t0
    beq     $t6,$t1,2f
     nop
    cache   0x14,0($t3)
2:  addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    .if \replacement
    b       .Lrfw_seed\@
     lw     $t3,RHT_HOT_SEED($a1)
.Lrfw_seeded\@:
    .else
    .if \incoming
    b       .Ldhr_incoming\@
     nop
.Ldhr_seed\@:
    .endif
    lw      $t3,RHT_HOT_SEED($a1)
    lw      $t0,0($t3)
    .endif
    lw      $t1,0($a2)
    rht_dtags RHT_DPRE
    itags   RHT_IPRE
    sync

    .if \refresh
    b       .Ldhr_refresh\@
    .if \incoming
     lw     $v1,RHT_PRIME+8($a1)
    .else
     lw     $s2,RHT_PRIME+8($a1)
    .endif
    .else
    /* Identify one fresh adjacent-line edge. Keep the two Count
       brackets in registers until after the final timed stamp. */
    lw      $t0,RHT_LINE($a1)
    addiu   $t1,$t0,-2
    lui     $t2,0xa440
    li      $t8,RHT_WAIT_LIMIT
    mfc0    $t7,$9
1:  rht_beam_read
    andi    $t6,$t4,0x3fe
    .if \pre
    beq     $t6,$t1,.Lrpb_pre\@
    .else
    beq     $t6,$t1,.Lrht_track\@
    .endif
     subu   $t9,$t5,$t7
    sltu    $t9,$t9,$t8
    bnez    $t9,1b
     nop
    b       .Lrht_fail\@
     nop
.Lrht_track\@:
    move    $s3,$t3
    move    $s5,$t4
    rht_beam_read
    andi    $t6,$t4,0x3fe
    bne     $t6,$t1,3f
     subu   $t9,$t5,$t7
    sltu    $t9,$t9,$t8
    bnez    $t9,.Lrht_track\@
     nop
    b       .Lrht_fail\@
     nop
3:  bne     $t6,$t0,.Lrht_fail\@
     move   $s4,$t5
    /* Equal last deliberate read in the primary demand page.
       The alternate lead crosses a 2 KiB page boundary. */
    .if \pre
    b       .Lrpb_post\@
     sw     $t4,RHT_BEAM+4($a1)
    .else
    sw      $t4,RHT_BEAM+4($a1)
    addiu   $t0,$s4,RHT_EDGE_AGE-RHT_PRIME_LEAD
    .endif
    .endif
.Lrht_prime_gate\@:
3:  mfc0    $t3,$9
    subu    $t3,$t3,$t0
    bltz    $t3,3b
     nop
    li      $t4,0xa0000000+(LRS_DEMAND & 0x1fffffff)+LRS_PRIME
    mfc0    $s6,$9
    lw      $fp,0($t4)
    mfc0    $s7,$9
    .if !\refresh
    move    $s2,$zero
    .endif
    .if !\incoming
    move    $s1,$zero
    move    $s0,$zero
    .endif

    li      $t0,RHT_SENTINEL
    move    $t1,$t0
    mtc1    $t0,$f4
    mtc1    $t0,$f6
    li      $v0,LRS_STORE_WORD
    .if !\incoming
    li      $v1,LRS_RESIDENT
    .endif
    .if !\phased
    addiu   $t0,$s4,RHT_EDGE_AGE
4:  mfc0    $t3,$9
    subu    $t3,$t3,$t0
    bltz    $t3,4b
     nop
    li      $t0,RHT_SENTINEL
    li      $t9,LRS_CODE+LRS_PAD_OFF+20
    accu_count_phase_jump
    .else
    .if \refresh
    addiu   $t8,$s4,RHT_REFRESH_AGE
    .else
    addiu   $t8,$s4,RHT_EDGE_AGE
    .endif
4:  mfc0    $t3,$9
    subu    $t3,$t3,$t8
    bltz    $t3,4b
     nop
    .if \refresh
    /* A late origin refill would disturb the prepared RDRAM page. */
    .if \incoming
    move    $t8,$v1
    li      $v1,LRS_RESIDENT
    .else
    move    $t8,$s2
    move    $s2,$zero
    .endif
    .else
    /* Reuse the sentinel already in t0. Read the caller's Count
       origin from the primer output slot before the phase gate. */
    lw      $t8,RHT_PRIME+8($a1)
    nop
    .endif
    li      $t9,LRS_CODE+LRS_PAD_OFF+20
    accu_count_phase_jump $t8
    .endif

    .org \name+LRS_PAD_OFF
    .rept 5
    nop
    .endr
    b       .Lrht_open\@
     nop

    .org \name+LRS_OPEN_OFF
.Lrht_open\@:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop

    .org \name+LRS_BODY_OFF
    /* Slot zero is LW or LWC1. Move the independent operation
       within the runway, keeping the same closing PC. In the
       separate first-demand arm, issue the first MFC0 in slot one.
       See VR4300 §3.2.1, Table 3-1 and §4.6.5/7. */
    .rept LRS_BODY_CLOCKS
    nop
    .endr

    .org \name+RHT_CLOSE
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $a3,$9
    sw      $t3,RHT_STAMPS($a1)
    sw      $t4,RHT_STAMPS+4($a1)
    sw      $t5,RHT_STAMPS+8($a1)
    sw      $t6,RHT_STAMPS+12($a1)
    sw      $t7,RHT_STAMPS+16($a1)
    sw      $t8,RHT_STAMPS+20($a1)
    sw      $a3,RHT_ORDERED($a1)
    sw      $s0,RHT_FIRST($a1)
    sw      $s1,RHT_FIRST+4($a1)
    sw      $s2,RHT_FIRST+8($a1)
    sw      $s3,RHT_EDGE($a1)
    sw      $s4,RHT_EDGE+4($a1)
    sw      $s5,RHT_BEAM($a1)
    sw      $s6,RHT_PRIME($a1)
    sw      $s7,RHT_PRIME+4($a1)
    sw      $fp,RHT_PRIME+8($a1)
    mfc1    $t2,$f4
    mfc1    $t3,$f6
    sw      $t0,RHT_VALUES($a1)
    sw      $t1,RHT_VALUES+4($a1)
    sw      $t2,RHT_VALUES+8($a1)
    sw      $t3,RHT_VALUES+12($a1)
    .if \refresh
    lui     $t3,0xa470
    .else
    lui     $t3,0xa440
    .endif
    lw      $t4,16($t3)
    sw      $t4,RHT_BEAM+8($a1)
    rht_dtags RHT_DPOST
    itags   RHT_IPOST
    ori     $v0,$zero,1
    b       .Lrht_done\@
     nop
.Lrht_fail\@:
    sw      $t4,RHT_BEAM+8($a1)
    sw      $t5,RHT_EDGE+4($a1)
    move    $v0,$zero
.Lrht_done\@:
    lw      $t6,RHT_SAVE_TAG($a1)
    lw      $t7,RHT_SAVE_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,RHT_SAVE_REGS($a1)
    ld      $s1,RHT_SAVE_REGS+8($a1)
    ld      $s2,RHT_SAVE_REGS+16($a1)
    ld      $s3,RHT_SAVE_REGS+24($a1)
    ld      $s4,RHT_SAVE_REGS+32($a1)
    ld      $s5,RHT_SAVE_REGS+40($a1)
    ld      $s6,RHT_SAVE_REGS+48($a1)
    ld      $s7,RHT_SAVE_REGS+56($a1)
    ld      $fp,RHT_SAVE_REGS+64($a1)
    jr      $ra
     nop
    .if \refresh
.Ldhr_refresh\@:
    lui     $t2,0xa470
    lw      $t1,16($t2)
    mfc0    $t7,$9
    li      $t8,RHT_WAIT_LIMIT
    lui     $t9,1
10: mfc0    $t3,$9
    lw      $t4,16($t2)
    mfc0    $t5,$9
    xor     $t6,$t1,$t4
    bne     $t6,$t9,11f
     and    $t6,$t4,$t9
    bnez    $t6,12f
     nop
11: subu    $t6,$t5,$t7
    sltu    $t6,$t6,$t8
    bnez    $t6,10b
     move   $t1,$t4
    b       .Lrht_fail\@
     nop
12: move    $s3,$t3
    move    $s4,$t5
    move    $s5,$t1
    sw      $t4,RHT_BEAM+4($a1)
    b       .Lrht_prime_gate\@
     addiu  $t0,$s4,RHT_REFRESH_AGE-RHT_PRIME_LEAD
    .endif
    .if \incoming
.Ldhr_incoming\@:
    /* The first gate precedes the seed and the fresh BANK/primer
       conditioning. The ordinary final gate still controls the timed LW. */
    move    $v0,$a3
    lw      $a3,RHT_LINE($a1)
    lw      $t8,RHT_PRIME+8($a1)
    addiu   $t9,$zero,(.Ldhr_incoming_pad\@-\name+20)&0xffff
    lui     $t0,LRS_CODE>>16
    addu    $t9,$t9,$t0
    addiu   $t9,$t9,LRS_CODE&0xffff
    accu_count_phase_jump $t8
.Ldhr_incoming_pad\@:
    .rept 5
    nop
    .endr
    b       .Ldhr_incoming_stamp\@
     nop
.Ldhr_incoming_stamp\@:
    mfc0    $s0,$9
    nop
    nop
    mfc0    $s1,$9
    nop
    nop
    nop
    nop
    mfc0    $s2,$9
    b       .Ldhr_seed\@
     move   $a3,$v0
    .endif
    .if \pre
.Lrpb_pre\@:
    /* Both arms warm the cached sham before waiting. Keep the line
       observer's prior sample in t3–t5 across the one-shot read. */
    li      $t9,LRS_DEMAND+LRS_PRIME
    lw      $fp,0($t9)
    /* The beam store and the phase origin occupy different lines.
       Warm both before the precursor so publishing the detected beam
       cannot reopen the work page between the edge and primer. */
    lw      $t6,RPB_POST_AGE($a1)
    lw      $t6,RPB_PRE_ADDR($a1)
    lw      $t6,RHT_PRIME+8($a1)
    lw      $t6,RHT_BEAM+4($a1)
    addiu   $t9,$t5,RPB_PRE_AGE-128
20: mfc0    $t6,$9
    subu    $t6,$t6,$t9
    bltz    $t6,20b
     nop
    li      $t9,0xa0000000+(LRS_DEMAND & 0x1fffffff)+LRS_PRIME
    lw      $t6,0($t9)
    addiu   $t9,$t5,RPB_PRE_AGE
21: mfc0    $t6,$9
    subu    $t6,$t6,$t9
    bltz    $t6,21b
     nop
    lw      $t9,RPB_PRE_ADDR($a1)
    mfc0    $t6,$9
    lw      $fp,0($t9)
    or      $fp,$fp,$zero
    mfc0    $t9,$9
    sw      $t6,RPB_PRE_OPEN($a1)
    sw      $t9,RPB_PRE_CLOSE($a1)
    sw      $fp,RPB_PRE_WORD($a1)
    b       .Lrht_track\@
     nop
.Lrpb_post\@:
    lw      $t0,RPB_POST_AGE($a1)
    b       .Lrht_prime_gate\@
     addu   $t0,$s4,$t0
    .org \name+RPB_CODE_BYTES
    .else
    .if \replacement
/* Dirty the seeded tag after the caller's final report access. The
   workspace and resident successor are at separate D-cache indices. */
.Lrfw_seed\@:
    lw      $t0,0($t3)
    lw      $t1,RHT_FIRST($a1)
    nop
    beqz    $t1,.Lrfw_seeded\@
     nop
    b       .Lrfw_seeded\@
     sw     $t1,0($t3)
    .endif
    .if \incoming
    .org \name+DHR_PHASE_CODE_BYTES
    .else
    .org \name+LRS_CODE_BYTES
    .endif
    .endif
\end:
    .endm

    rht_worker rht_image,rht_end
    rht_worker rpb_image,rpb_end,1,1
    rht_worker rht_epoch_image,rht_epoch_end,0,1
    rht_worker rfw_image,rfw_end,0,1,1,1
    rht_worker dhr_image,dhr_end,0,1,0,1
    rht_worker dhr_phase_image,dhr_phase_end,0,1,0,1,1
    .set pop
