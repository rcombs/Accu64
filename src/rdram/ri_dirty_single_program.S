#include "ri_dirty_single_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dsw_image,"a",@progbits
    .balign 32
    .globl dsw_image,dsw_follow,dsw_finish
    .globl dsw_tail_read,dsw_tail_close,dsw_tail_jump,dsw_tail_end

    .macro dsw_ri lo,hi,word
    mfc0    \lo,$9
    lw      \word,0($s1)
    mfc0    \hi,$9
    .endm

    .macro dsw_dtag addr,offset,record
    cache   0x05,\offset(\addr)
    nop
    mfc0    $t0,$28
    sw      $t0,\record($s0)
    .endm

dsw_image:
    /* The saved frame and the BANK brackets use fixed uncached scratch.
       Accesses between primer and close are independent of the stack. */
    sd      $ra,DSW_SAVED($a0)
    sd      $s0,DSW_SAVED+8($a0)
    sd      $s1,DSW_SAVED+16($a0)
    sd      $s2,DSW_SAVED+24($a0)
    sd      $s3,DSW_SAVED+32($a0)
    sd      $s4,DSW_SAVED+40($a0)
    sd      $s5,DSW_SAVED+48($a0)
    sd      $s6,DSW_SAVED+56($a0)
    sd      $s7,DSW_SAVED+64($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,DSW_TAG_SAVE($a0)
    sw      $t1,DSW_TAG_SAVE+4($a0)
    move    $s0,$a0
    li      $s1,0xa4700010
    li      $s2,DSR_TARGET
    move    $s4,$a1
    li      $s5,DSR_MARK
    lw      $s3,DSW_LEAD($s0)
    lw      $t2,DSW_DIRTY($s0)
    lw      $a3,DSW_FALLING($s0)
    li      $t1,DSW_VICTIM
    li      $t3,DSR_DIRTY
    lw      $t4,12($t1)
    lw      $t5,28($t1)
    or      $t5,$t5,$t4
    beqz    $t2,.Ltags
     nop
    sw      $t3,12($t1)
.Ltags:
    dsw_dtag $t1,0,DSW_BEFORE_TAGS
    dsw_dtag $t1,16,DSW_BEFORE_TAGS+4

    /* The copied image, including all pads and the post poll, fits
       without I-index repeats. This is the last instruction warming. */
    li      $t0,DSW_CODE
    addiu   $t1,$t0,DSW_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    dsw_ri  $k0,$k1,$t8
    addiu   $v0,$s0,DSW_PRE
2:  bal     .Ledge
     nop
    srl     $t5,$t8,16
    andi    $t5,$t5,1
    bne     $t5,$a3,2b
     nop
    addiu   $s7,$zero,DSW_EDGES-1
3:  bal     .Ledge
     addiu  $v0,$v0,DSW_BRACKET_BYTES
    addiu   $s7,$s7,-1
    bnez    $s7,3b
     nop

    /* Anchor this launch to the last observed bracket midpoint.
       The prime precedes both SWs and the local refresh window. */
    sltiu   $t0,$s3,DSW_QUIET+DSW_QUIET_PHASES
    beqz    $t0,.Lgoal
     addu   $t1,$s3,$t2
    /* The three separated quiet controls deliberately open at all
       even physical phases. Leave the dense scan's leads unchanged. */
    subu    $t7,$t1,$s4
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    addiu   $t0,$s3,3-DSW_QUIET
    subu    $t7,$t0,$t7
    reduce  3
    addu    $t1,$t1,$t7
.Lgoal:
    move    $s3,$t1
    sw      $s3,DSW_GOAL($s0)
    addiu   $t2,$s3,-DSW_PRIMER_LEAD
    ori     $t1,$zero,1
    sw      $t1,DSW_STAGE($s0)
    addiu   $s6,$s3,-7
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,4b
     nop
    lw      $a1,DSW_PRIMER-DSR_TARGET($s2)
    or      $a1,$a1,$zero
    mfc0    $a2,$9

    /* The Count poll has six CPU clocks per iteration. Align the
       poll to the exact requested Count and its even CPU half. The
       final opening stamp is 14 clocks after the decisive poll. */
    subu    $t7,$s6,$s4
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    sll     $t7,$t7,1
    addiu   $t7,$t7,2
    reduce  6
    move    $a3,$t7
    lui     $t9,DSW_CODE>>16
    ori     $t9,$t9,(DSW_CODE&0xffff)+(.Lgate-dsw_image)+20
    accu_count_phase_jump $s4
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lpoll
     nop
    .org dsw_image+DSW_STORE_OFF-15*4
.Lpoll:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s6
    nop
    bltz    $v0,.Lpoll
     nop
    /* VR4300 UM §6.3.3. Three and five clock gaps identify the
       opening half with the shared phase gate. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    /* VR4300 UM §§4.6.6–7, 11.3.2 and 12.5.3. The miss reads a
       replacement line before the outgoing dirty line writes.
       Only register instructions or the selected clean successor
       follow this SW before the first closing stamp. */
    sw      $s5,0($s2)
dsw_follow:
    .org dsw_image+DSW_CLOSE_OFF

dsw_finish:
    dsw_ri  $k0,$k1,$t8
    sw      $k0,DSW_INITIAL($s0)
    sw      $k1,DSW_INITIAL+4($s0)
    sw      $t8,DSW_INITIAL+8($s0)
    sw      $a2,DSW_PRIMER_COUNT($s0)
    sw      $a1,DSW_PRIMER_VALUE($s0)
    sw      $t0,DSW_OPEN($s0)
    sw      $t1,DSW_OPEN+4($s0)
    sw      $t2,DSW_OPEN+8($s0)
    sw      $t3,DSW_CLOSE($s0)
    sw      $t4,DSW_CLOSE+4($s0)
    sw      $t5,DSW_CLOSE+8($s0)
    addiu   $v0,$s0,DSW_POST
    addiu   $s7,$zero,DSW_EDGES
5:  bal     .Ledge
     nop
    addiu   $s7,$s7,-1
    bnez    $s7,5b
     addiu  $v0,$v0,DSW_BRACKET_BYTES

    /* Tag and backing snapshots precede any cache feedback.
       No cache hit writeback runs until after these witnesses. */
    dsw_dtag $s2,0,DSW_AFTER_TAGS
    dsw_dtag $s2,16,DSW_AFTER_TAGS+4
    dsw_dtag $s2,DSW_PRIMER-DSR_TARGET,DSW_AFTER_TAGS+8
    lui     $t3,0x2000
    or      $t4,$s2,$t3
    li      $t1,DSW_VICTIM
    or      $t3,$t3,$t1
    lw      $t5,12($t3)
    lw      $t6,28($t3)
    lw      $t7,0($t4)
    lw      $t8,16($t4)
    sw      $t5,DSW_BACKING($s0)
    sw      $t6,DSW_BACKING+4($s0)
    sw      $t7,DSW_BACKING+8($s0)
    sw      $t8,DSW_BACKING+12($s0)
    lw      $t2,DSW_KIND($s0)
    lw      $t4,0($s2)
    beqz    $t2,.Lonly
     sw     $t4,DSW_CACHED($s0)
    lw      $t4,16($s2)
    b       .Ldata
     cache  0x15,16($s2)
.Lonly:
    lw      $t4,28($t1)
.Ldata:
    sw      $t4,DSW_CACHED+4($s0)
    cache   0x15,0($s2)
    ori     $t0,$zero,2
    sw      $t0,DSW_STAGE($s0)
.Ldone:
    lw      $t0,DSW_TAG_SAVE($s0)
    lw      $t1,DSW_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,DSW_SAVED($s0)
    ld      $s1,DSW_SAVED+16($s0)
    ld      $s2,DSW_SAVED+24($s0)
    ld      $s3,DSW_SAVED+32($s0)
    ld      $s4,DSW_SAVED+40($s0)
    ld      $s5,DSW_SAVED+48($s0)
    ld      $s6,DSW_SAVED+56($s0)
    ld      $s7,DSW_SAVED+64($s0)
    jr      $ra
     ld     $s0,DSW_SAVED+8($s0)

.Ledge:
    mfc0    $v1,$9
    addiu   $v1,$v1,12000
    .balign 32
6:  dsw_ri  $t0,$t1,$t4
    xor     $t5,$t8,$t4
    sll     $t5,$t5,15
    bltz    $t5,7f
     subu   $t5,$t1,$v1
    move    $k0,$t0
    move    $k1,$t1
    bltz    $t5,6b
     move   $t8,$t4
    b       .Ldone
     nop
7:  sw      $k0,0($v0)
    sw      $k1,4($v0)
    sw      $t8,8($v0)
    sw      $t0,12($v0)
    sw      $t1,16($v0)
    sw      $t4,20($v0)
    subu    $t2,$t1,$k0
    srl     $t2,$t2,1
    addu    $t2,$t2,$k0
    move    $k0,$t0
    move    $k1,$t1
    jr      $ra
     move   $t8,$t4
    .org dsw_image+DSW_CODE_BYTES

dsw_tail_read:
    sw      $s5,16($s2)
dsw_tail_close:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
dsw_tail_jump:
    nop                         /* Installed J to the fixed reader. */
    nop
dsw_tail_end:
    .set pop
