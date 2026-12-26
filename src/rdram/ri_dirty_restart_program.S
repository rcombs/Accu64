#include "ri_dirty_restart_layout.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_dirty_restart,"a",@progbits
    .balign 32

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

    .macro dsr_pc reg,image,label
    lui    \reg,DSR_CODE>>16
    ori    \reg,\reg,(DSR_CODE&0xffff)+(\label-\image)
    .endm

    .macro dsr_worker image,store,restart,admission,paired=0,falling=0,spacing=0,pen=0,mixed=0,stream=0
    .globl \image, \store, \restart
\image:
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

    .if \stream
    li     $t0,DSR_STREAM_VICTIM
    addiu  $t1,$t0,DSR_STREAM_BYTES
    .else
    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
    .endif
1:  cache  0x01,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,1b
     nop
    .if \stream
    li     $t0,DSR_STREAM_VICTIM
    li     $t3,DSR_DIRTY
2:  lw     $t2,12($t0)
    or     $t2,$t2,$zero
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    sll    $t4,$s6,4
    li     $t0,DSR_STREAM_VICTIM
    addu   $t0,$t0,$t4
    beq    $t0,$t1,.Ltag_pre\@
     nop
2:  sw     $t3,12($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    .else
    li     $t0,DSR_VICTIM
    li     $t3,DSR_DIRTY
    .if \paired
    /* Prime the same clean prefix on both visits. Only the victim
       of the terminal allocation can be dirty at launch. */
2:  lw     $t2,12($t0)
    or     $t2,$t2,$zero
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    .if \mixed
    b      .Lmix_prime\@
     nop
    .else
    li     $t0,DSR_TERMINAL_VICTIM
    beqz   $s6,.Ltag_pre\@
     nop
    sw     $t3,12($t0)
    .endif
    .org \image+(.Ladmit_seed_end-dsr_admit_image)
    .else
    beqz   $s6,.Lclean\@
     nop
2:  sw     $t3,12($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    b      .Ltag_pre\@
     nop
.Lclean\@:
    lw     $t2,12($t0)
    or     $t2,$t2,$zero
    addiu  $t0,$t0,16
    bne    $t0,$t1,.Lclean\@
     nop
    .if \admission
.Ladmit_seed_end:
    .endif
    .endif
    .endif

.Ltag_pre\@:
    .if \stream
    li     $t0,DSR_STREAM_VICTIM
    .elseif \pen
    b      .Lpen_prime\@
     lui   $t0,DSR_VICTIM>>16
.Lpen_tag_pre\@:
    .else
    li     $t0,DSR_VICTIM
    .endif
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
    .if \admission
    lw     $s6,DSR_DWELL($s0)
    .else
    nop
    .endif
    .if \stream
    lw     $k0,DSR_GRID_EPOCH($s0)
    lw     $k1,DSR_GRID_VALID($s0)
    .else
    .if \spacing
    lw     $k0,DSR_SPACE_SHIFT($s0)
    .else
    .if \mixed && !\falling
    .globl dsr_grid_load_slot
dsr_grid_load_slot:
    .endif
    nop
    .endif
    .endif
    nop
    mfc0   $t1,$28
    sw     $t1,DSR_ITAGS($s0)
    move   $a1,$t0
    sync

    /* The alternate image changes only this poll's branch polarity.
       All subsequent instructions assemble at the same scratch PCs. */
    sru_refresh_poll 2048,\falling
    beqz   $v1,.Lflush\@
     lw    $t1,0($s1)
    dsr_record $v0,$t7,$t1,DSR_PRE
    .if \mixed && !\falling
    .globl dsr_grid_branch_slot
dsr_grid_branch_slot:
    .endif
    .if \stream
    b      .Lgrid_start\@
     nop
    .else
    addu   $t2,$t7,$s7
5:  mfc0   $t0,$9
    subu   $t0,$t0,$t2
    bltz   $t0,5b
     nop
    .endif
.Ledge_ready\@:
    dsr_pc $t9,\image,.Lgate\@+20
    accu_count_phase_jump $a2

    .balign 32
.Lgate\@:
    .rept 5
    nop
    .endr
    .if \spacing
    b      .Lspace_launch\@
    .else
    b      .Lopen\@
    .endif
    .if \admission
    .if \pen
     addiu $a3,$s3,-16
    .else
     move  $a3,$s3
    .endif
    .else
     nop
    .endif
.Lopen\@:
    mfc0   $t0,$9
    nop
    nop
    mfc0   $t1,$9
    nop
    nop
    nop
    nop
    mfc0   $t2,$9
    .if \stream
\store:
    /* The last write is the same instruction on every line and
       issues in the counted branch's delay slot, including the stop. */
    sw     $s5,0($s2)
    sw     $s5,4($s2)
    sw     $s5,8($s2)
    addiu  $s2,$s2,16
    bne    $s2,$s3,\store
     sw    $s5,-4($s2)
    .else
    .if \mixed
    dsr_pc $t9,\image,.Lmix_before\@
    .elseif \pen
    dsr_pc $t9,\image,.Lpen_route\@
    .else
    dsr_pc $t9,\image,.Lcut\@
    .endif
.Loffer\@:
    .if \admission
    /* The original allocating SW occupies the branch delay slot.
       The prefix falls through; the redirected launch takes the branch. */
    .if \mixed
    beq    $s2,$a0,.Lmix_allocated\@
    .else
    beq    $s2,$a0,.Lallocated\@
    .endif
    .else
    move   $a3,$s3
    .endif
\store:
    /* One allocating SW and three stores to the same 16-byte line.
       Keep the same store PCs across the interruption. See VR4300 UM
       §§4.6.6–7 and 11.3.2 for allocation and dirty writeback. */
    sw     $s5,0($s2)
    sw     $s5,4($s2)
    sw     $s5,8($s2)
    sw     $s5,12($s2)
    addiu  $s2,$s2,16
    bne    $s2,$a3,\store
     nop
    jr     $t9
     nop
.Lcut\@:
    dsr_pc $t7,\image,.Lresume\@
    dsr_taps $t3,$t4,$t5
    jr     $a1
     nop
.Lresume\@:
    .if \admission
    .if \spacing
    b      .Lspace_resume\@
    .else
    b      .Ladmit_resume\@
    .endif
     nop
    .rept 4
    nop
    .endr
    .else
    beq    $s2,$s4,.Lfinish\@
     move  $a3,$s4
    dsr_pc $t9,\image,.Lfinish\@
    b      \store
     nop
    .endif
    .endif
.Lfinish\@:
    dsr_taps $t6,$t7,$t8
    sync
    .if \stream
    /* Retain a second triplet after SYNC, ahead of the first RI read.
       The backing checks later witness actual victim writebacks. */
    dsr_taps $t3,$t4,$t5
    .endif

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
    .if !\mixed
    dsr_record $t3,$t4,$t5,DSR_CUT
    .endif
    dsr_record $t6,$t7,$t8,DSR_CLOSE
    dsr_record $v0,$a1,$v1,DSR_POST
    dsr_record $a0,$a3,$a2,DSR_NEXT
    .if \spacing
    sw     $k0,DSR_SPACE_OFFER($s0)
    .if \pen
    nop
    .else
    subu   $s4,$s4,$s3
    .endif
    .endif

    li     $t0,DSR_RESTART
    cache  0x04,0($t0)
    nop
    nop
    nop
    mfc0   $t1,$28
    sw     $t1,DSR_ITAGS+4($s0)

    /* Check all 512 tags before any explicit writeback, then witness
       the first and last displaced words and the next untouched word. */
    .if \stream
    li     $t0,DSR_STREAM_VICTIM
    addiu  $t1,$t0,DSR_STREAM_BYTES
    addiu  $a1,$s3,-DSR_CACHE
    .else
    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
    addiu  $a1,$s4,-DSR_CACHE
    .endif
    li     $a0,DSR_TARGET-DSR_CACHE
    li     $t7,0x1ffff000
    li     $t8,0x0fffffc0
    ori    $t6,$zero,0xc0
    .if \spacing
    .if \pen
    addiu  $k0,$a1,-32
    .else
    addiu  $k0,$a1,-16
    .endif
    .endif
    move   $t2,$zero
8:  cache  0x05,0($t0)
    sltu   $t3,$t0,$a0
    bnez   $t3,9f
     sltu  $t3,$t0,$a1
    beqz   $t3,9f
     nop
    addiu  $t4,$t0,DSR_CACHE
    .if \spacing
    bne    $t0,$k0,.Lspace_tag\@
     nop
    .if \pen
    move   $t4,$s3
    .else
    addu   $t4,$t4,$s3
    .endif
.Lspace_tag\@:
    .endif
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
    .if \stream
    /* Before flushing the resident lines, witness every dirty word
       displaced by the prefix and every untouched victim word. */
    sw     $s6,DSR_WORDS+4($s0)
    sw     $s4,DSR_WORDS+8($s0)
    li     $t0,(DSR_STREAM_VICTIM|0x20000000)+12
    addiu  $t1,$t0,DSR_STREAM_BYTES
    lw     $t2,DSR_VSTATE($s0)
    sll    $t2,$t2,4
    addu   $t2,$t2,$t0
    lui    $t3,0x2000
    or     $a1,$a1,$t3
    addiu  $a1,$a1,12
    li     $t3,0x1fffffff
    li     $t4,DSR_SEED
    li     $t5,DSR_DIRTY
    move   $t6,$zero
.Lstream_backing\@:
    lw     $t7,0($t0)
    and    $t8,$t0,$t3
    xor    $t8,$t8,$t4
    sltu   $t9,$t0,$t2
    sltu   $a0,$t0,$a1
    xori   $a0,$a0,1
    or     $t9,$t9,$a0
    bnez   $t9,12f
     nop
    move   $t8,$t5
12:
    xor    $t7,$t7,$t8
    sltu   $t7,$zero,$t7
    addu   $t6,$t6,$t7
    addiu  $t0,$t0,16
    bne    $t0,$t1,.Lstream_backing\@
     nop
    sw     $t6,DSR_WORDS($s0)
    .elseif \mixed
    /* Observe the two original backing words before the explicit
       cache flush. A dirty line beyond the selected cut still lives
       in D-cache and must not have changed its backing word. */
    li     $t0,DSR_PEN_VICTIM|0x20000000
    lw     $t1,12($t0)
    lw     $t2,28($t0)
    dsr_record $t1,$t2,$zero,DSR_WORDS
    .else
    lui    $t0,0x2000
    or     $a0,$a0,$t0
    or     $a1,$a1,$t0
    lw     $t1,12($a0)
    lw     $t2,-4($a1)
    lw     $t3,12($a1)
    dsr_record $t1,$t2,$t3,DSR_WORDS
    .endif
    ori    $t1,$zero,1
    sw     $t1,DSR_DONE($s0)
.Lflush\@:
    .if \stream
    li     $t0,DSR_STREAM_VICTIM
    addiu  $t1,$t0,DSR_STREAM_BYTES
    .else
    li     $t0,DSR_VICTIM
    addiu  $t1,$t0,DSR_CACHE
    .endif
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
    .if \mixed && !\falling
    .globl dsr_grid_save_slot
dsr_grid_save_slot:
    .endif
     nop

    .if \spacing
    .org \image+0x590
.Lspace_launch\@:
    /* Both transfers enter the same warmed NOP runway. The first
       executes 48-gap NOPs before the prefix, the second gap NOPs
       before the SW. Moving whole six-clock groups preserves phase.
       VR4300 UM §§4.5, 4.6.6–7 and 6.3.3. */
    dsr_pc $a2,\image,.Lspace_sled_end\@
    subu   $s7,$a2,$s6
    addu   $a2,$a2,$s6
    addiu  $a2,$a2,-4*DSR_SPACE_TOTAL
    dsr_pc $k1,\image,.Lspace_open\@
    .if \pen
    move   $a0,$s3
    nop
    .else
    addu   $a0,$s3,$k0
    addu   $s4,$s4,$k0
    .endif
    move   $s3,$k0
    jr     $a2
     nop
.Lspace_open\@:
    dsr_pc $k1,\image,.Loffer\@
    b      .Lopen\@
     move  $s6,$zero
.Lspace_resume\@:
    /* This jump and the runway exit occupy the four clocks of the
       original resume path. The exit's delay slot observes Count
       two CPU clocks before the original allocating SW. */
    jr     $s7
     move  $s2,$a0
    .rept DSR_SPACE_TOTAL
    nop
    .endr
.Lspace_sled_end\@:
    jr     $k1
     mfc0  $k0,$9
    .if \pen
/* Redirect only the last of the 15 prefix lines. The route is in
   front of that line, leaving its SW-to-terminal path intact.
   See VR4300 UM §§4.6.6–7 for store allocation and writeback. */
.Lpen_route\@:
    move   $s2,$s3
    addiu  $a3,$s2,16
    dsr_pc $t9,\image,.Lcut\@
    .rept DSR_PEN_ROUTE_CLOCKS-8
    nop
    .endr
    b      \store
     nop
.Lpen_prime\@:
    lw     $a0,DSR_PEN_PRIME($s0)
    ori    $t0,$t0,DSR_VICTIM&0xffff
    lw     $t2,0($a0)
    or     $t2,$t2,$zero
    cache  0x05,0($a0)
    nop
    nop
    nop
    mfc0   $t2,$28
    b      .Lpen_tag_pre\@
     sw    $t2,DSR_PEN_TAG($s0)
    .endif
    .endif

    .if \mixed
    .org \image+0x590
.Lmix_prime\@:
    li     $t0,DSR_PEN_VICTIM
    andi   $t2,$s6,DSR_MIX_DIRTY_PEN
    beqz   $t2,.Lmix_prime_final\@
     nop
    sw     $t3,12($t0)
.Lmix_prime_final\@:
    li     $t0,DSR_TERMINAL_VICTIM
    andi   $t2,$s6,DSR_MIX_DIRTY_FINAL
    beqz   $t2,.Ltag_pre\@
     nop
    b      .Ltag_pre\@
     sw    $t3,12($t0)

.Lmix_before\@:
    beqz   $s6,.Lfinish\@
     move  $a0,$s2
    b      .Loffer\@
     nop
.Lmix_allocated\@:
    /* Stop after the allocating SW, or finish that line with the
       original three stores and take the next allocation at the
       same SW PC. No observation occurs between the two allocations.
       VR4300 UM §§4.6.6–7 and 11.3.2. */
    addiu  $s6,$s6,-1
    beqz   $s6,.Lfinish\@
     addiu $a0,$s2,16
    move   $a3,$a0
    dsr_pc $t9,\image,.Loffer\@
    b      \store+4
     nop
    .endif

    .if \mixed || \stream
    /* The grid selectors use the same instruction image and replace
       three slots outside the scored path. The independent RI poll
       still supplies the measured bracket. The first high stamp is
       the common phase reference for the nine-arm cohort. */
    .if \mixed && !\falling
    .globl dsr_grid_gate
dsr_grid_gate:
    .endif
.Lgrid_start\@:
    move   $t0,$t7
    beqz   $k1,.Lgrid_ready\@
     nop
    subu   $t1,$t7,$k0
    addiu  $t1,$t1,DSR_BANK_PERIOD/2
    li     $t3,DSR_BANK_PERIOD
    divu   $zero,$t1,$t3
    mflo   $t1
    multu  $t1,$t3
    mflo   $t1
    addu   $t0,$k0,$t1
.Lgrid_ready\@:
    .if \stream
    sw     $t0,DSR_SPACE_OFFER($s0)
    /* Order the uncached victim and demand guard reads after the
       trace stores. Only warmed instructions run on the gate. */
    li     $t1,DSR_STREAM_VICTIM|0x20000000
    lw     $s6,-4($t1)
    li     $t1,DSR_TARGET|0x20000000
    lw     $s4,-4($t1)
    or     $s4,$s4,$zero
    .endif
    move   $k0,$t0
    bal    .Lgrid_half_gate\@
     addu  $v0,$t0,$s7
    b      .Ledge_ready\@
     nop

/* As in RSA1, the next instruction after BAL opens at the
   selected Count half. Using the first half removes the old
   polling loop's two-Count quantization before the DPC gate. */
.Lgrid_half_gate\@:
    mfc0   $t0,$9
    nop
    nop
    mfc0   $t1,$9
    subu   $t1,$t1,$t0
    addiu  $t1,$t1,-1
    subu   $t0,$v0,$t0
    sll    $t0,$t0,1
    subu   $t0,$t0,$t1
    addiu  $t0,$t0,-21
    bltz   $t0,.Lflush\@
     andi  $t1,$t0,1
    srl    $t0,$t0,1
    beqz   $t1,14f
     nop
    nop
14: bnez   $t0,14b
     addiu $t0,$t0,-1
    jr     $ra
     nop
    .endif

    .org \image+DSR_RESTART_OFF
\restart:
    jr     $t7
     nop
    .if \admission
    .balign 32
.Ladmit_resume\@:
    beq    $s2,$s4,.Lfinish\@
     move  $a3,$s4
    b      .Loffer\@
     move  $a0,$s2
.Lallocated\@:
    /* Isolate the first allocating SW. The dwell touches only this
       resident image before the same-line writes and next allocation. */
    beqz   $s6,.Ldwell_end\@
     nop
    .rept DSR_ADMIT_WAIT
    nop
    .endr
.Ldwell_end\@:
    addiu  $a2,$s2,16
    beq    $a2,$s4,.Ltake_partial\@
     nop
    dsr_pc $t9,\image,.Lfinish\@
    b      \store+4
     nop
.Ltake_partial\@:
    b      .Lfinish\@
     move  $s2,$a2
    .endif
    .org \image+DSR_CODE_BYTES

    .endm

    dsr_worker dsr_image,dsr_store,dsr_restart,0
    dsr_worker dsr_admit_image,dsr_admit_store,dsr_admit_restart,1
    dsr_worker dsr_pair_image,dsr_pair_store,dsr_pair_restart,1,1
    dsr_worker dsr_falling_image,dsr_falling_store,dsr_falling_restart,1,1,1
    dsr_worker dsr_space_image,dsr_space_store,dsr_space_restart,1,1,0,1
    dsr_worker dsr_pen_image,dsr_pen_store,dsr_pen_restart,1,1,0,1,1
    dsr_worker dsr_pen_fall_image,dsr_pen_fall_store,dsr_pen_fall_restart,1,1,1,1,1
    dsr_worker dsr_mix_image,dsr_mix_store,dsr_mix_restart,1,1,0,0,0,1
    dsr_worker dsr_mix_fall_image,dsr_mix_fall_store,dsr_mix_fall_restart,1,1,1,0,0,1
    dsr_worker dsr_stream_image,dsr_stream_store,dsr_stream_restart,0,0,0,0,0,0,1
    dsr_worker dsr_stream_fall_image,dsr_stream_fall_store,dsr_stream_fall_restart,0,0,1,0,0,0,1

    .globl dsr_grid_load,dsr_grid_save
dsr_grid_load:
    lw     $k0,DSR_GRID_EPOCH($s0)
    lw     $k1,DSR_GRID_VALID($s0)
dsr_grid_save:
    sw     $k0,DSR_CUT($t0)

    .globl dsr_word_cut
dsr_word_cut:
    /* The one- and two-word cuts copy this branch into the next SW
       slot. Its delay slot advances past the one allocated line.
       Both then use the same Count triplet and zero-tail return. */
    jr     $t9
     addiu $s2,$s2,16
    .set pop
