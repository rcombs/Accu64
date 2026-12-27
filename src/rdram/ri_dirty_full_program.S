#include "ri_dirty_full_layout.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_dirty_full,"a",@progbits
    .balign 32
    .globl dfs_image

    .macro stamp a,b,c,gap
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    .rept \gap-1
    nop
    .endr
    mfc0    \c,$9
    .endm

    .macro record offset,a,b,c
    sw      \a,\offset($s0)
    sw      \b,\offset+4($s0)
    sw      \c,\offset+8($s0)
    .endm

dfs_image:
    /* The work record is uncached. No stack or cached-data access
       occurs from the cache clear through the tag/backing checks. */
    sd      $ra,DFS_SAVED($a0)
    sd      $s0,DFS_SAVED+8($a0)
    sd      $s1,DFS_SAVED+16($a0)
    sd      $s2,DFS_SAVED+24($a0)
    sd      $s3,DFS_SAVED+32($a0)
    sd      $s4,DFS_SAVED+40($a0)
    sd      $s5,DFS_SAVED+48($a0)
    sd      $s6,DFS_SAVED+56($a0)
    sd      $s7,DFS_SAVED+64($a0)
    sd      $s8,DFS_SAVED+72($a0)
    mfc0    $t0,$28
    sw      $t0,DFS_SAVED+80($a0)
    move    $s0,$a0
    li      $s1,DFS_TARGET
    lw      $s2,DFS_END($a0)
    move    $s3,$a1
    move    $s4,$a2
    lw      $a2,DFS_EPOCH($s0)
    move    $t0,$s1
    addiu   $t1,$t0,DSR_CACHE
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    li      $t0,DSR_CODE
    addiu   $t1,$t0,DSR_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $s8,DFS_OPTIONS($s0)
    andi    $t0,$s8,DFS_COLD_ENTRY
    li      $t1,DSR_CODE+DFS_ENTRY_OFF
    beqz    $t0,1f
     nop
    cache   0x10,0($t1)
1:  cache   0x04,0($t1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,DFS_I_BEFORE($s0)
    sync

    beqz    $a3,.Lfall
     nop
    sru_refresh_poll 1024
    b       .Lanchor
     nop
.Lfall:
    sru_refresh_poll 1024,1
.Lanchor:
    beqz    $v1,.Lreturn
     lw     $a1,16($t9)
    move    $s5,$v0
    move    $s6,$t7
    andi    $t0,$s8,DFS_PAIR_SECOND
    beqz    $t0,.Laligned
     move   $s7,$s6
    b       .Lproject
     nop
.Laligned:
    record  DFS_ANCHOR,$s5,$s6,$a1
    sw      $s7,DFS_GRID($s0)
    sw      $s8,DFS_OPTIONS($s0)
    lw      $t3,DFS_LEAD($s0)

    /* Evict inherited RDRAM rows in every bank and witness the
       clean mask before the final same-page guard read. */
    li      $t0,0xa0004000
    li      $t1,0xa0804000
    lui     $t2,0x0010
1:  lw      $zero,0($t0)
    lw      $zero,0x800($t0)
    addu    $t0,$t0,$t2
    bne     $t0,$t1,1b
     nop
    lui     $t0,0xa470
    lw      $s8,28($t0)
    li      $t0,(DFS_TARGET | 0x20000000)-16
    mfc0    $k0,$9
    lw      $k1,0($t0)
    or      $k1,$k1,$zero
    mfc0    $s5,$9

    /* The gate uses an observed BANK opening and the DPC origin.
       The Count half and the sampled entry cannot depend on the
       length or measured duration of this prefix. */
    addu    $v0,$t3,$s7
    subu    $t7,$v0,$s3
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    srl     $t3,$s4,1
    addiu   $t3,$t3,3
    subu    $t7,$t3,$t7
    reduce  3
    addu    $t2,$v0,$t7
    addiu   $t2,$t2,-7
    move    $a3,$s4
    li      $a0,DSR_MARK
    lui     $t9,DSR_CODE>>16
    ori     $t9,$t9,(DSR_CODE&0xffff)+(.Lpad-dfs_image)+20
    accu_count_phase_jump $s3
.Lpad:
    .space 20,0
    b       .Lpoll
     nop
.Lpoll:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$t2
    nop
    bltz    $v0,.Lpoll
     nop
    stamp   $t0,$t1,$t2,5
    /* Both variants take this same jump. The first line alone
       may miss in I-cache. The store loop remains warm. */
    li      $t9,DSR_CODE+DFS_ENTRY_OFF
    jr      $t9
     nop

    .org dfs_image+DFS_ENTRY_OFF
    stamp   $v0,$v1,$a3,5
    b       .Lstore
     nop
    .org dfs_image+DFS_STORE_OFF
.Lstore:
    /* VR4300 UM §§11.3.2–3: 16-byte D-cache lines, 8 KiB direct
       mapped. Sequential allocation first revisits index zero at
       line 513. The branch delay slot executes on the final line. */
    sw      $a0,0($s1)
    sw      $a0,4($s1)
    sw      $a0,8($s1)
    nop
    nop
    nop
    addiu   $s1,$s1,16
    bne     $s1,$s2,.Lstore
     sw     $a0,-4($s1)

    stamp   $t3,$t4,$t5,3
    sync
    stamp   $t6,$t7,$t8,3
    lui     $a2,0xa470
    mfc0    $a1,$9
    lw      $a2,16($a2)
    mfc0    $t9,$9
    record  DFS_POST,$a1,$t9,$a2
    record  DFS_OPEN,$t0,$t1,$t2
    record  DFS_ENTRY,$v0,$v1,$a3
    record  DFS_TERMINAL,$t3,$t4,$t5
    record  DFS_DRAIN,$t6,$t7,$t8
    record  DFS_PRIME,$k0,$s5,$k1
    sw      $s8,DFS_MASK($s0)
    li      $t0,DSR_CODE+DFS_ENTRY_OFF
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,DFS_I_AFTER($s0)

    /* See which lines reached RAM before explicit writeback. Check
       the outer words in each line while all resident tags are live.
       The caller checks every word after the flush. */
    li      $t0,DFS_TARGET
    addiu   $t1,$s2,-DSR_CACHE
    sltu    $t2,$t0,$t1
    bnez    $t2,1f
     nop
    move    $t1,$t0
1:
    lui     $a1,0x2000
    move    $t3,$zero
    beq     $t0,$t1,.Lresident
     nop
.Levicted:
    or      $t2,$t0,$a1
    lw      $t4,0($t2)
    lw      $t5,12($t2)
    xor     $t4,$t4,$a0
    xor     $t5,$t5,$a0
    or      $t4,$t4,$t5
    sltiu   $t4,$t4,1
    addu    $t3,$t3,$t4
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Levicted
     nop
.Lresident:
    sw      $t3,DFS_EVICTED($s0)
    li      $a0,DSR_SEED
    li      $a2,0x1ffff000
    li      $a3,0x0fffffc0
    move    $t3,$zero
    move    $t8,$zero
1:  cache   0x05,0($t0)
    and     $t2,$t0,$a2
    srl     $t2,$t2,4
    ori     $t2,$t2,0xc0
    mfc0    $t4,$28
    and     $t4,$t4,$a3
    xor     $t4,$t4,$t2
    sltiu   $t4,$t4,1
    addu    $t8,$t8,$t4
    or      $t2,$t0,$a1
    lw      $t4,0($t2)
    lw      $t5,12($t2)
    xor     $t4,$t4,$a0
    xor     $t5,$t5,$a0
    or      $t4,$t4,$t5
    sltiu   $t4,$t4,1
    addu    $t3,$t3,$t4
    addiu   $t0,$t0,16
    bne     $t0,$s2,1b
     nop
    sw      $t3,DFS_RETAINED($s0)
    sw      $t8,DFS_TAGS($s0)
1:  cache   0x01,0($t1)
    addiu   $t1,$t1,16
    bne     $t1,$s2,1b
     nop
    sync
    ori     $t0,$zero,1
    sw      $t0,DFS_DONE($s0)
.Lreturn:
    lw      $t0,DFS_SAVED+80($s0)
    mtc0    $t0,$28
    move    $t0,$s0
    ld      $ra,DFS_SAVED($t0)
    ld      $s0,DFS_SAVED+8($t0)
    ld      $s1,DFS_SAVED+16($t0)
    ld      $s2,DFS_SAVED+24($t0)
    ld      $s3,DFS_SAVED+32($t0)
    ld      $s4,DFS_SAVED+40($t0)
    ld      $s5,DFS_SAVED+48($t0)
    ld      $s6,DFS_SAVED+56($t0)
    ld      $s7,DFS_SAVED+64($t0)
    ld      $s8,DFS_SAVED+72($t0)
    jr      $ra
     nop

    .org dfs_image+0x700
.Lproject:
    /* Resume only the immediately preceding warm/cold partner's
       grid. A local edge always supplies a usable launch if the
       projection exceeds its period cap or original Count guard. */
    subu    $t2,$s6,$a2
    addiu   $t2,$t2,DSR_BANK_PERIOD/2
    ori     $t3,$zero,DSR_BANK_PERIOD
    divu    $zero,$t2,$t3
    mflo    $t2
    beqz    $t2,.Laligned
     sltiu  $t4,$t2,DFS_LOCAL_PERIODS+1
    beqz    $t4,.Laligned
     nop
    multu   $t2,$t3
    mflo    $t0
    addu    $t0,$a2,$t0
    subu    $t4,$t0,$s6
    addiu   $t4,$t4,DFS_LOCAL_WINDOW
    sltiu   $t4,$t4,2*DFS_LOCAL_WINDOW+1
    beqz    $t4,.Laligned
     nop
    /* The guarded DPC gate rounds the resulting opening to the
       requested residue. No further BANK opportunity is needed. */
    move    $s7,$t0
    ori     $s8,$s8,DFS_PAIR_GRID
    b       .Laligned
     nop
    .org dfs_image+DSR_CODE_BYTES
    .set pop
