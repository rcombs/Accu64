#include "dcache_index_page_layout.h"
#include "dcache_index_loop.inc"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dcache_index_page_image,"a",@progbits
    .balign 32
    .globl iwp_image, iwp_end, iwp_issue, iwp_read
iwp_image:
    /* a0 = cached train, a1 = uncached primer, a2 = dirty prefix,
       a3 = uncached work area, all within reserved scratch. */
    move    $v0,$a3
    sd      $s0,IWP_SAVE($v0)
    sd      $s1,IWP_SAVE+8($v0)
    sd      $s2,IWP_SAVE+16($v0)
    sd      $s3,IWP_SAVE+24($v0)
    sd      $s4,IWP_SAVE+32($v0)
    sd      $s5,IWP_SAVE+40($v0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,IWP_TAGS($v0)
    sw      $t1,IWP_TAGS+4($v0)
    move    $s0,$a0
    lui     $s1,0x2000
    or      $s1,$s1,$s0
.Ldirty_limit:
    move    $s2,$a2
    lw      $s3,IWP_READ($v0)
    lw      $s4,IWP_ORIGIN($v0)
    lw      $a3,IWP_PHASE($v0)

    /* The caller has invalidated these indices before seeding RAM.
       Load both guards and the whole train, then dirty the prefix. */
.Lfill_address:
    addiu   $t0,$s0,-16
.Lfill_count:
    ori     $t1,$zero,IWP_LINES+2
1:  lw      $t2,0($t0)
    addiu   $t1,$t1,-1
    bnez    $t1,1b
     addiu  $t0,$t0,16
.Ldirty_address:
    move    $t0,$s0
.Ldirty_index:
    move    $t1,$zero
    beqz    $s2,3f
     lui    $t6,0x9900
2:  or      $t2,$t6,$t1
    sw      $t2,0($t0)
    addiu   $t1,$t1,1
    bne     $t1,$s2,2b
     addiu  $t0,$t0,16

3:  move    $t0,$s0
    move    $t1,$s1
    move    $t2,$zero
    move    $t7,$zero
    lui     $t8,0x1100
4:  addiu   $t3,$t2,1
    sll     $t3,$t3,2
    or      $t3,$t3,$t8
    lw      $t4,0($t1)
    xor     $t4,$t4,$t3
    sltu    $t4,$zero,$t4
    addu    $t7,$t7,$t4
.Lwas_dirty:
    sltu    $t4,$t2,$s2
    subu    $t4,$zero,$t4
    or      $t5,$t6,$t2
    xor     $t5,$t5,$t3
    and     $t5,$t5,$t4
    xor     $t3,$t3,$t5
    lw      $t4,0($t0)
    xor     $t4,$t4,$t3
    sltu    $t4,$zero,$t4
    addu    $t7,$t7,$t4
    addiu   $t2,$t2,1
    addiu   $t1,$t1,16
.Lcheck_count:
    sltiu   $t4,$t2,IWP_LINES
    bnez    $t4,4b
     addiu  $t0,$t0,16
    sw      $t7,IWP_PRE($v0)
    sync

.Lwarm:
    /* The full copied path is resident. The same uncached load opens
       the starting row after the setup stores, then only registers,
       Count and the indexed writebacks are used until the suffix LW. */
    li      $t0,IWP_CODE
.Lwarm_limit:
    addiu   $t1,$t0,iwp_end-iwp_image
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop
.Lprime:
    lw      $s5,0($a1)
.Lprime_use:
    or      $s5,$s5,$zero
.Llaunch:
    move    $t0,$s0
.Lissue_count:
    ori     $t1,$zero,IWP_LINES
    li      $t9,IWP_CODE
    addiu   $t9,$t9,.Lphase_branch-iwp_image
    accu_count_phase_jump $s4
    .rept 5
    nop
    .endr
.Lphase_branch:
    b       .Lopen
     nop
.Lopen:
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $t4,$9
    nop
iwp_issue:
    dcache_index_loop $t0,$t1
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
iwp_read:
    lw      $s1,0($s3)
    or      $s1,$s1,$zero
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $v1,$9

    sw      $t2,IWP_STAMP($v0)
    sw      $t3,IWP_STAMP+4($v0)
    sw      $t4,IWP_STAMP+8($v0)
    sw      $t5,IWP_STAMP+12($v0)
    sw      $t6,IWP_STAMP+16($v0)
    sw      $t7,IWP_STAMP+20($v0)
    sw      $t8,IWP_STAMP+24($v0)
    sw      $t9,IWP_STAMP+28($v0)
    sw      $v1,IWP_STAMP+32($v0)
    sw      $s5,IWP_PRIME_WORD($v0)
    sw      $s1,IWP_READ_WORD($v0)
.Lpublish:
    sync

    /* Check invalidation before returning to C and before any cached
       accesses can alter these indices. The two bracketing indices
       must still hold the original clean guard lines. */
.Lpost_index:
    move    $t0,$s0
.Linvalid_count:
    ori     $t1,$zero,IWP_LINES
    move    $t7,$zero
6:  cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    nop
    andi    $t2,$t2,0xc0
    sltu    $t2,$zero,$t2
    addu    $t7,$t7,$t2
    addiu   $t1,$t1,-1
    bnez    $t1,6b
     addiu  $t0,$t0,16

    /* t0 is the trailing guard and the leading guard is s0-16. */
.Lcached_guards:
    li      $t6,0xffffffc0
    li      $t5,0x1ffff000
    .irp displacement,0,1
    cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    and     $t3,$t0,$t5
    srl     $t3,$t3,4
    ori     $t3,$t3,0xc0
    and     $t2,$t2,$t6
    xor     $t2,$t2,$t3
    sltu    $t2,$zero,$t2
    addu    $t7,$t7,$t2
    addiu   $t0,$s0,-16
    .endr
.Lfinish:
    sw      $t7,IWP_POST($v0)
    lw      $t0,IWP_TAGS($v0)
    lw      $t1,IWP_TAGS+4($v0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,IWP_SAVE($v0)
    ld      $s1,IWP_SAVE+8($v0)
    ld      $s2,IWP_SAVE+16($v0)
    ld      $s3,IWP_SAVE+24($v0)
    ld      $s4,IWP_SAVE+32($v0)
    ld      $s5,IWP_SAVE+40($v0)
    jr      $ra
     nop
    .balign 32
iwp_end:

    /* The trailing arm patches only the preparation and its witness.
       The caller supplies the first dirty index minus one in a2. */
    .globl iwp_tail_patch
iwp_tail_patch:
    .word   (.Ldirty_limit-iwp_image)/4
    ori     $s2,$zero,IWP_LINES
    .word   (.Ldirty_address-iwp_image)/4
    addiu   $t0,$s0,0
    .word   (.Ldirty_index-iwp_image)/4
    ori     $t1,$zero,0
    .word   (.Lwas_dirty-iwp_image)/4
    sltu    $t4,$a2,$t2
    /* A full sweep occupies every index. Its bracketing words are
       checked in RAM after the timed path, since caching either guard
       would displace a line belonging to the train. The launch, phase
       gate, CACHE loop, ordered read and Count stamps stay at their
       existing addresses. */
    .globl iwl_patch
iwl_patch:
    .word   (.Lfill_address-iwp_image)/4
    move    $t0,$s0
    .word   (.Lfill_count-iwp_image)/4
    ori     $t1,$zero,IWL_LINES
    .word   (.Lcheck_count-iwp_image)/4
    sltiu   $t4,$t2,IWL_LINES
    .word   (.Lissue_count-iwp_image)/4
    ori     $t1,$zero,IWL_LINES
    .word   (.Linvalid_count-iwp_image)/4
    ori     $t1,$zero,IWL_LINES
    .word   (.Lcached_guards-iwp_image)/4
    .word   0x10000000 | ((.Lfinish-.Lcached_guards-4)/4)

    .globl iwb_patch, iwb_prepare, iwb_prepare_end
iwb_patch:
    .word   (.Lfill_address-iwp_image)/4
    .word   0x10000000 | ((IWB_PREP_CODE-IWP_CODE-(.Lfill_address-iwp_image)-4)/4)
    .word   (.Lfill_count-iwp_image)/4
    nop
    .word   (.Lissue_count-iwp_image)/4
    ori     $t1,$zero,IWB_LINES
    .word   (.Linvalid_count-iwp_image)/4
    ori     $t1,$zero,IWB_LINES

    .balign 32
iwb_prepare:
    /* A descriptor carries the selected physical tag, old and staged
       first words, and space for the raw TagLo witness. Zero address
       leaves the previously invalidated index empty. */
    addiu   $t0,$s0,-16
    ori     $t1,$zero,IWB_LINES+2
    dcache_index_loop $t0,$t1
    lw      $t0,-16($s0)
    lw      $t0,IWB_LINES*16($s0)
    move    $t0,$s0
    ori     $t1,$zero,IWB_LINES
    move    $t7,$zero
    li      $a0,0x0fffffc0
1:  lw      $t2,0($s2)
    beqz    $t2,3f
     move   $t8,$zero
    lw      $t3,4($s2)
    lw      $t4,8($s2)
    lw      $t5,0($t2)
    xor     $t5,$t5,$t3
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    beq     $t3,$t4,2f
     lui    $t9,0x2000
    sw      $t4,0($t2)
2:  lw      $t5,0($t2)
    xor     $t5,$t5,$t4
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    or      $t9,$t9,$t2
    lw      $t5,0($t9)
    xor     $t5,$t5,$t3
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    sll     $t8,$t2,3
    srl     $t8,$t8,15
    sll     $t8,$t8,8
    ori     $t8,$t8,0xc0
    and     $t8,$t8,$a0
3:  cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t5,$28
    sw      $t5,12($s2)
    move    $t6,$a0
    bnez    $t2,4f
     nop
    ori     $t6,$zero,0xc0
4:  and     $t5,$t5,$t6
    xor     $t5,$t5,$t8
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    addiu   $s2,$s2,16
    addiu   $t1,$t1,-1
    bnez    $t1,1b
     addiu  $t0,$t0,16
    sw      $t7,IWP_PRE($v0)
    sync
    /* Refill the measured image before the absolute RI-relative gate.
       Return to the original primer and phase gate with no intervening
       external access. Earlier preparation can move without changing
       the launch time or either measured PC. */
    li      $t0,IWP_CODE
    addiu   $t1,$t0,IWP_WARM_BYTES
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop
    lw      $t8,IWB_LAUNCH_FLOOR($v0)
    li      $t9,IWP_CODE
    addiu   $t9,$t9,.Lprime-iwp_image
6:  mfc0    $t7,$9
    subu    $t7,$t7,$t8
    bltz    $t7,6b
     nop
    jr      $t9
     nop
iwb_prepare_end:

    .macro ivw_branch_at site,target
    .word   (\site-iwp_image)/4
    .word   0x10000000 | ((IVW_CODE-IWP_CODE+\target-ivw_gate-(\site-iwp_image)-4)/4)
    .endm

    .globl ivw_patch, ivw_gate, ivw_end
ivw_patch:
    .word   (.Lfill_count-iwp_image)/4
    ori     $t1,$zero,IVW_LINES+2
    .word   (.Lcheck_count-iwp_image)/4
    sltiu   $t4,$t2,IVW_LINES
    .word   (.Lissue_count-iwp_image)/4
    ori     $t1,$zero,IVW_LINES
    .word   (.Linvalid_count-iwp_image)/4
    ori     $t1,$zero,IVW_LINES
    .word   (.Lwarm_limit-iwp_image)/4
    addiu   $t1,$t0,IWP_WARM_BYTES
    ivw_branch_at .Lprime, ivw_gate
    .word   (.Lprime_use-iwp_image)/4
    nop
    ivw_branch_at .Lpublish, .Livw_post
    .word   (.Lpost_index-iwp_image)/4
    sync

    .macro ivw_ri offset
    lui     $t4,0xa470
    mfc0    $t5,$9
    lw      $t6,16($t4)
    mfc0    $t7,$9
    sw      $t5,\offset($s2)
    sw      $t6,\offset+4($s2)
    sw      $t7,\offset+8($s2)
    .endm

    .balign 32
ivw_gate:
    li      $s2,IVW_WORK
    move    $a2,$ra
    bal     .Livw_poll
     lui    $t0,0xa440
    beqz    $t5,.Livw_no_first
     move   $ra,$a2
    addiu   $t3,$t2,-3
    sw      $t3,IVW_EDGE($s2)
    sw      $t2,IVW_EDGE+4($s2)
    lw      $t3,16($t0)
    sw      $t3,IVW_VI_FIRST($s2)
    ori     $t3,$zero,IVW_FOLLOW
    sw      $t3,12($t0)
    sw      $zero,16($t0)
    sync
    lw      $t8,IVW_AGE($s2)
    addu    $t8,$t8,$t2
    addiu   $t8,$t8,-160
1:  mfc0    $t7,$9
    subu    $t7,$t7,$t8
    bltz    $t7,1b
     nop
    ivw_ri IVW_RI_FIRST
    lw      $s5,0($a1)
    or      $s5,$s5,$zero
    addiu   $t8,$t8,128
2:  mfc0    $t7,$9
    subu    $t7,$t7,$t8
    bltz    $t7,2b
     nop
    b       .Livw_launch
     nop
.Livw_no_first:
    ori     $t5,$zero,1
    sw      $t5,IVW_FAULT($s2)
.Livw_launch:
    li      $t9,IWP_CODE
    addiu   $t9,$t9,.Llaunch-iwp_image
    jr      $t9
     nop

.Livw_post:
    ivw_ri IVW_RI_AFTER
    lui     $t0,0xa440
    lw      $t3,16($t0)
    sw      $t3,IVW_VI_AFTER($s2)
    lw      $t3,IVW_FAULT($s2)
    bnez    $t3,.Livw_return
     move   $a2,$ra
    bal     .Livw_poll
     nop
    move    $ra,$a2
    bnez    $t5,3f
     ori    $t3,$zero,2
    b       .Livw_return
     sw     $t3,IVW_FAULT($s2)
3:  addiu   $t3,$t2,-3
    sw      $t3,IVW_NEXT($s2)
    sw      $t2,IVW_NEXT+4($s2)
    lw      $t3,16($t0)
    sw      $t3,IVW_VI_NEXT($s2)
.Livw_return:
    sw      $zero,16($t0)
    li      $t9,IWP_CODE
    addiu   $t9,$t9,.Linvalid_count-iwp_image
    jr      $t9
     move   $t0,$s0

.Livw_poll:
    /* Same six-clock Cause grid as VAA1. The Count read is four
       clocks after the first positive IP2 observation. */
    lui     $t6,4
4:  mfc0    $t1,$13
    andi    $t5,$t1,0x400
    bnez    $t5,5f
     addiu  $t6,$t6,-1
    bnez    $t6,4b
     nop
    jr      $ra
     move   $t2,$zero
5:  mfc0    $t2,$9
    jr      $ra
     addiu  $t2,$t2,-2
    .balign 32
ivw_end:
    .set pop
