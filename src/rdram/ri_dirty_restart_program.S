#include "ri_dirty_restart_layout.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_dirty_restart,"a",@progbits
    .balign 32
    .globl dsr_image, dsr_store, dsr_restart

    .macro dsr_taps first,middle,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \middle,$9
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro dsr_record first,middle,last,slot
    sw     \first,\slot($s0)
    sw     \middle,\slot+4($s0)
    sw     \last,\slot+8($s0)
    .endm

    .macro dsr_pc reg,label
    lui    \reg,DSR_CODE>>16
    ori    \reg,\reg,(DSR_CODE&0xffff)+(\label-dsr_image)
    .endm

dsr_image:
    /* All D-cache indices are under test. Store the saved frame and
       later observations through fixed uncached scratch, off the path. */
    sd     $ra,DSR_SAVED($a0)
    sd     $s0,DSR_SAVED+8($a0)
    sd     $s1,DSR_SAVED+16($a0)
    sd     $s2,DSR_SAVED+24($a0)
    sd     $s3,DSR_SAVED+32($a0)
    sd     $s4,DSR_SAVED+40($a0)
    sd     $s5,DSR_SAVED+48($a0)
    sd     $s6,DSR_SAVED+56($a0)
    sd     $s7,DSR_SAVED+64($a0)
    mfc0   $t0,$28
    mfc0   $t1,$29
    sw     $t0,DSR_SAVED+72($a0)
    sw     $t1,DSR_SAVED+76($a0)
    move   $s0,$a0
    li     $s1,0xa4700010
    li     $s2,DSR_TARGET
    lw     $s3,DSR_LIMIT($s0)
    lw     $t0,DSR_TAIL($s0)
    lw     $s6,DSR_VSTATE($s0)
    lw     $s7,DSR_LEAD($s0)
    sll    $t0,$t0,4
    addu   $s4,$s3,$t0
    li     $s5,DSR_MARK

    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
1:  cache  0x01,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,1b
     nop
    li     $t0,DSR_VICTIM
    li     $t3,DSR_DIRTY
    beqz   $s6,.Lclean
     nop
2:  sw     $t3,12($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    b      .Ltag_pre
     nop
.Lclean:
    lw     $t2,12($t0)
    or     $t2,$t2,$zero
    addiu  $t0,$t0,16
    bne    $t0,$t1,.Lclean
     nop

.Ltag_pre:
    li     $t0,DSR_VICTIM
    li     $t7,0x1ffff000
    li     $t8,0x0fffffc0
    /* Index Load Tag reports both resident data states as 0xc0.
       The backing readbacks below distinguish their writebacks. */
    ori    $t6,$zero,0xc0
    move   $t2,$zero
3:  cache  0x05,0($t0)
    and    $t4,$t0,$t7
    srl    $t4,$t4,4
    or     $t4,$t4,$t6
    mfc0   $t5,$28
    and    $t5,$t5,$t8
    xor    $t5,$t5,$t4
    sltu   $t5,$zero,$t5
    addu   $t2,$t2,$t5
    addiu  $t0,$t0,16
    bne    $t0,$t1,3b
     nop
    sw     $t2,DSR_DTAGS($s0)

    li     $t0,DSR_CODE
    addiu  $t1,$t0,DSR_CODE_BYTES
4:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,4b
     nop
    li     $t0,DSR_RESTART
    /* Both arms issue one Hit Invalidate at the same index.
       The warm arm addresses an unmatched tag. */
    cache  0x10,0($a1)
    cache  0x04,0($t0)
    nop
    nop
    nop
    mfc0   $t1,$28
    sw     $t1,DSR_ITAGS($s0)
    move   $a1,$t0
    sync

    sru_refresh_poll
    beqz   $v1,.Lflush
     lw    $t1,0($s1)
    dsr_record $v0,$t7,$t1,DSR_PRE
    addu   $t2,$t7,$s7
5:  mfc0   $t0,$9
    subu   $t0,$t0,$t2
    bltz   $t0,5b
     nop
    dsr_pc $t9,.Lgate+20
    accu_count_phase_jump $a2

    .balign 32
.Lgate:
    .rept 5
    nop
    .endr
    b      .Lopen
     nop
.Lopen:
    mfc0   $t0,$9
    nop
    nop
    mfc0   $t1,$9
    nop
    nop
    nop
    nop
    mfc0   $t2,$9
    dsr_pc $t9,.Lcut
    move   $a3,$s3
dsr_store:
    /* One allocating SW and three stores to the same 16-byte line.
       Keep the same store PCs across the interruption. See VR4300 UM
       §§4.6.6–7 and 11.3.2 for allocation and dirty writeback. */
    sw     $s5,0($s2)
    sw     $s5,4($s2)
    sw     $s5,8($s2)
    sw     $s5,12($s2)
    addiu  $s2,$s2,16
    bne    $s2,$a3,dsr_store
     nop
    jr     $t9
     nop
.Lcut:
    dsr_pc $t7,.Lresume
    dsr_taps $t3,$t4,$t5
    jr     $a1
     nop
.Lresume:
    beq    $s2,$s4,.Lfinish
     move  $a3,$s4
    dsr_pc $t9,.Lfinish
    b      dsr_store
     nop
.Lfinish:
    dsr_taps $t6,$t7,$t8
    sync

    /* Bracket the first RI read after the terminal triplet and then
       the first subsequent change, with no poll inside the train. */
    mfc0   $v0,$9
    lw     $v1,0($s1)
    mfc0   $a1,$9
    move   $a0,$v0
6:  mfc0   $t9,$9
    lw     $a2,0($s1)
    mfc0   $a3,$9
    xor    $ra,$v1,$a2
    srl    $ra,$ra,16
    andi   $ra,$ra,1
    bnez   $ra,7f
     subu  $ra,$a3,$a1
    sltiu  $ra,$ra,6000
    bnez   $ra,6b
     move  $a0,$t9
7:
    dsr_record $t0,$t1,$t2,DSR_OPEN
    dsr_record $t3,$t4,$t5,DSR_CUT
    dsr_record $t6,$t7,$t8,DSR_CLOSE
    dsr_record $v0,$a1,$v1,DSR_POST
    dsr_record $a0,$a3,$a2,DSR_NEXT

    li     $t0,DSR_RESTART
    cache  0x04,0($t0)
    nop
    nop
    nop
    mfc0   $t1,$28
    sw     $t1,DSR_ITAGS+4($s0)

    /* Check all 512 tags before any explicit writeback, then witness
       the first and last displaced words and the next untouched word. */
    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
    li     $a0,DSR_TARGET-DSR_CACHE
    addiu  $a1,$s4,-DSR_CACHE
    li     $t7,0x1ffff000
    li     $t8,0x0fffffc0
    ori    $t6,$zero,0xc0
    move   $t2,$zero
8:  cache  0x05,0($t0)
    sltu   $t3,$t0,$a0
    bnez   $t3,9f
     sltu  $t3,$t0,$a1
    beqz   $t3,9f
     nop
    addiu  $t4,$t0,DSR_CACHE
    and    $t4,$t4,$t7
    srl    $t4,$t4,4
    b      10f
     ori   $t4,$t4,0xc0
9:  and    $t4,$t0,$t7
    srl    $t4,$t4,4
    or     $t4,$t4,$t6
10: mfc0   $t5,$28
    and    $t5,$t5,$t8
    xor    $t5,$t5,$t4
    sltu   $t5,$zero,$t5
    addu   $t2,$t2,$t5
    addiu  $t0,$t0,16
    bne    $t0,$t1,8b
     nop
    sw     $t2,DSR_DTAGS+4($s0)
    lui    $t0,0x2000
    or     $a0,$a0,$t0
    or     $a1,$a1,$t0
    lw     $t1,12($a0)
    lw     $t2,-4($a1)
    lw     $t3,12($a1)
    dsr_record $t1,$t2,$t3,DSR_WORDS
    ori    $t1,$zero,1
    sw     $t1,DSR_DONE($s0)
.Lflush:
    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
11: cache  0x01,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,11b
     nop
    sync
    move   $t0,$s0
    lw     $t1,DSR_SAVED+72($t0)
    lw     $t2,DSR_SAVED+76($t0)
    mtc0   $t1,$28
    mtc0   $t2,$29
    ld     $ra,DSR_SAVED($t0)
    ld     $s0,DSR_SAVED+8($t0)
    ld     $s1,DSR_SAVED+16($t0)
    ld     $s2,DSR_SAVED+24($t0)
    ld     $s3,DSR_SAVED+32($t0)
    ld     $s4,DSR_SAVED+40($t0)
    ld     $s5,DSR_SAVED+48($t0)
    ld     $s6,DSR_SAVED+56($t0)
    ld     $s7,DSR_SAVED+64($t0)
    jr     $ra
     nop

    .org dsr_image+DSR_RESTART_OFF
dsr_restart:
    jr     $t7
     nop
    .org dsr_image+DSR_CODE_BYTES

    .globl dsr_word_cut
dsr_word_cut:
    /* The one- and two-word cuts copy this branch into the next SW
       slot. Its delay slot advances past the one allocated line.
       Both then use the same Count triplet and zero-tail return. */
    jr     $t9
     addiu $s2,$s2,16
    .set pop
