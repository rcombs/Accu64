#include "icache_branch_fallthrough_layout.h"

    .balign 32
    .globl bft_image, bft_open, bft_close
    .globl bft_body, bft_target, bft_witness
    .globl bft_before_ri, bft_after_ri, bft_launch, bft_spare
    .macro bft_tag offset,base,out,stamp=
    cache   0x04,\offset(\base)
    nop
    nop
    mfc0    \out,$28
    .ifnb \stamp
    mfc0    \stamp,$9
    .else
    nop
    .endif
    .endm

bft_image:
    /* a0 = branch PC, a1 = prepared index resident, a2 = fixed live
       frame, a3 = requested opening phase. No stack on this path. */
    sd      $s0,BFT_SAVED_REGS($a2)
    sd      $s1,BFT_SAVED_REGS+8($a2)
    sd      $s2,BFT_SAVED_REGS+16($a2)
    sd      $s3,BFT_SAVED_REGS+24($a2)
    sd      $s4,BFT_SAVED_REGS+32($a2)
    sd      $s5,BFT_SAVED_REGS+40($a2)
    sd      $s6,BFT_SAVED_REGS+48($a2)
    sd      $s7,BFT_SAVED_REGS+56($a2)
    move    $s7,$ra
    mfc0    $t3,$28
    mfc0    $t4,$29
    sw      $t3,BFT_SAVED_TAG($a2)
    sw      $t4,BFT_SAVED_TAG+4($a2)
    lw      $s1,BFT_INPUT($a2)
    lw      $v0,BFT_ORIGIN($a2)
    li      $s2,BFT_TARGET
    lui     $s0,(BFT_CODE >> 16)
    ori     $s0,$s0,%lo(BFT_CODE+(bft_close-bft_image))
    li      $t3,BFT_CODE
    addiu   $t4,$t3,BFT_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    cache   0x14,0($a0)
    cache   0x14,0($s2)
    cache   0x14,0($a1)
    bft_tag 0,$a0,$t3
    sw      $t3,BFT_TAGS($a2)
    bft_tag 0,$s2,$t3
    sw      $t3,BFT_TAGS+4($a2)
    bft_tag 32,$a0,$t3
    sw      $t3,BFT_TAGS+8($a2)
bft_before_ri:
    lui     $t3,0xa470
    lw      $t3,16($t3)
bft_after_ri:
    sw      $t3,BFT_RI($a2)
    sync

    /* H_START stays closed. Sample a new ordinary scanline before
       entering the Count-only delay, then keep all output in registers. */
    lui     $v1,0xa440
    mfc0    $s5,$9
    lw      $s4,16($v1)
    lui     $t5,0x0010
    addu    $t5,$t5,$s5
2:  mfc0    $t6,$9
    lw      $t4,16($v1)
    mfc0    $s6,$9
    addiu   $t0,$s4,2
    xor     $t0,$t0,$t4
    sltiu   $t1,$t4,IVP_FIRST_LINE
    or      $t0,$t0,$t1
    sltiu   $t1,$t4,IVP_LAST_LINE+1
    xori    $t1,$t1,1
    or      $t0,$t0,$t1
    beqz    $t0,3f
     subu   $t2,$s6,$t5
    bgez    $t2,.Lbft_abort
     move   $s4,$t4
    b       2b
     move   $s5,$t6
3:  move    $s4,$t4
    lui     $t9,(BFT_CODE >> 16)
    ori     $t9,$t9,%lo(BFT_CODE+(.Lbft_pad-bft_image)+20)
    ori     $ra,$zero,BFT_LINK_SEED
    move    $s3,$zero
    mfc0    $t6,$9
4:  subu    $t6,$t6,$s6
    sltiu   $t6,$t6,IVP_AGE
    bnez    $t6,4b
     mfc0   $t6,$9
    accu_count_phase_jump $v0

    .balign 32
.Lbft_pad:
    .rept 5
    nop
    .endr
    b       .Lbft_stamp
     nop
.Lbft_stamp:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
bft_open:
    mfc0    $t8,$9
    nop
bft_launch:
    jr      $a0
     nop

    .balign 32
bft_close:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9

    /* Index Load Tag is nonfilling. Only the later explicit call
       can replace the follower with the alias. */
    bft_tag 32,$a0,$t4
    move    $a1,$ra
    li      $s2,BFT_WITNESS
    bft_tag 32,$a0,$t5,$a3
    mfc0    $t3,$9
    jalr    $s2
     nop
    mfc0    $t9,$9
    mfc0    $s0,$9
    sw      $t6,BFT_STAMPS($a2)
    sw      $t7,BFT_STAMPS+4($a2)
    sw      $t8,BFT_STAMPS+8($a2)
    sw      $t0,BFT_STAMPS+12($a2)
    sw      $t1,BFT_STAMPS+16($a2)
    sw      $t2,BFT_STAMPS+20($a2)
    sw      $t4,BFT_TAGS+12($a2)
    sw      $t5,BFT_TAGS+16($a2)
    bft_tag 0,$s2,$t4
    sw      $t4,BFT_TAGS+20($a2)
    sw      $v0,BFT_MARKER($a2)
    sw      $s3,BFT_SLOT($a2)
    sw      $a1,BFT_LINK($a2)
    sw      $t3,BFT_LATER($a2)
    sw      $t9,BFT_LATER+4($a2)
    sw      $v1,BFT_LATER+8($a2)
    sw      $a3,BFT_ALIAS_BEFORE($a2)
    sw      $s0,BFT_ALIAS_NEXT($a2)
    sw      $s1,BLA_SUCCESSOR_NEXT($a2)
    lui     $t4,0xa440
    lw      $t4,16($t4)
    sw      $s4,BFT_BEAM($a2)
    sw      $t4,BFT_BEAM+4($a2)
    sw      $s5,BFT_EDGE($a2)
    sw      $s6,BFT_EDGE+4($a2)
    lui     $t3,0xa470
    lw      $t3,16($t3)
    sw      $t3,BFT_RI+4($a2)
    b       .Lbft_done
     move   $v0,$zero
.Lbft_abort:
    ori     $v0,$zero,1
.Lbft_done:
    lw      $t3,BFT_SAVED_TAG($a2)
    lw      $t4,BFT_SAVED_TAG+4($a2)
    mtc0    $t3,$28
    mtc0    $t4,$29
    move    $ra,$s7
    ld      $s0,BFT_SAVED_REGS($a2)
    ld      $s1,BFT_SAVED_REGS+8($a2)
    ld      $s2,BFT_SAVED_REGS+16($a2)
    ld      $s3,BFT_SAVED_REGS+24($a2)
    ld      $s4,BFT_SAVED_REGS+32($a2)
    ld      $s5,BFT_SAVED_REGS+40($a2)
    ld      $s6,BFT_SAVED_REGS+48($a2)
    ld      $s7,BFT_SAVED_REGS+56($a2)
    jr      $ra
     nop
bft_spare:
    .org bft_image+BFT_CODE_BYTES

    /* VR4300 User's Manual §4.2: the instruction after the branch
       executes as a delay slot. C inserts both the branch and its
       slot in these two lines. Offset 28 puts the slot in line 2. */
bft_body:
    jr      $s0
     ori    $v0,$zero,BFT_SAME_MARK
    .org bft_body+36
    jr      $s0
     ori    $v0,$zero,BFT_NEXT_MARK
    .org bft_body+64

bft_target:
    jr      $s0
     ori    $v0,$zero,BFT_FAR_MARK
    .org bft_target+32

bft_witness:
    jr      $ra
     ori    $v1,$zero,BFT_ALIAS_MARK
    .org bft_witness+32

    .globl bla_entry_hook, bla_entry_return, bla_entry_end, bla_launch, bla_inside
bla_entry_hook:
    /* Keep a0 at the predecessor for all indexed tag operations. Read
       the actual entry before the VI gate, including direct follower +4. */
    lw      $a1,BLA_ENTRY($a2)
    lui     $t3,0xa470
bla_entry_return:
    b       bla_entry_return
     lw     $t3,16($t3)
bla_entry_end:
bla_launch:
    jr      $a1
bla_inside:
    /* Separate arm only. Both witnesses stay in the successor cache line. */
    mfc0    $ra,$9
    mfc0    $s1,$9
