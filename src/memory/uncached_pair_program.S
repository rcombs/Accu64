#include "uncached_pair_layout.h"
#include "contention/quiet_window.inc"
#include "cpu/count_phase_gate.inc"

    .section .rodata.uncached_pair,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl ucp_image, ucp_end, ucp_first, ucp_second, ucp_gap
    .globl ucp_prefix, ucp_count, ucp_loop, ucp_load, ucp_stop
    .globl ucp_first_observed, ucp_indirect, ucp_pad_end

ucp_image:
    b       .Lsetup
     nop

    /* These offsets match the #781 scratch routine. The original
       visit falls through from the same quiet stop into the same path. */
    .org ucp_image+0x84
.Loriginal:
    quiet_line_align $t9,$t0,$t1,$t5,$v1,0
.Lprimes:
    lui     $t5,0x2000
    or      $t5,$t6,$t5
ucp_first:
    lw      $t5,0($t5)
ucp_second:
    lw      $t8,0($t8)
ucp_gap:
    nop
    nop
    nop

    /* Count is half rate (VR4300 UM §6.3.3). Keep this triplet and
       the first-use schedule unchanged in both observation paths.
       Uncached loads and cached misses request different transfer
       sizes (§§11.3.2, 12.5.2 and 12.5.4). */
ucp_prefix:
    mfc0    $t9,$9
    nop
    nop
    mfc0    $at,$9
    nop
    nop
    b       ucp_count
     nop
    .org ucp_image+0x120
ucp_count:
    mfc0    $v0,$9
    nop
    nop
    nop
ucp_loop:
    srlv    $t0,$t3,$a1
    sllv    $t1,$t3,$t7
    or      $t0,$t0,$t1
    andi    $t0,$t0,127
    sll     $t0,$t0,4
    addu    $t0,$t0,$t6
ucp_load:
    lw      $t1,0($t0)
    addu    $t4,$t4,$a2
    sll     $t5,$t2,5
    addu    $t2,$t5,$t2
    xor     $t2,$t2,$t1
    addiu   $a0,$a0,-1
    bnez    $a0,ucp_loop
     addiu  $t3,$t3,1
    sync
ucp_stop:
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $a0,$9
    nop
    nop

    sw      $t9,UCP_STAMPS($a3)
    sw      $at,UCP_STAMPS+4($a3)
    sw      $v0,UCP_STAMPS+8($a3)
    sw      $v1,UCP_STAMPS+12($a3)
    sw      $t5,UCP_STAMPS+16($a3)
    sw      $a0,UCP_STAMPS+20($a3)
    sw      $s0,UCP_OPEN($a3)
    sw      $s1,UCP_OPEN+4($a3)
    sw      $s2,UCP_OPEN+8($a3)
    sw      $s6,UCP_PRE_TAG($a3)
    sw      $k0,UCP_VALUES($a3)
    sw      $t8,UCP_VALUES+4($a3)
    sw      $t2,UCP_CHECKSUM($a3)
    sw      $t4,UCP_SUM($a3)
    sw      $t1,UCP_WORD($a3)
    cache   0x05,0($t6)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,UCP_POST_TAG($a3)
    ori     $t0,$zero,1
    sw      $t0,UCP_DONE($a3)

.Lrestore:
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80

.Lsetup:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    sd      $ra,72($sp)
    /* The original window's timeout returns through the saved frame. */
    li      $ra,UCP_CODE
    addiu   $ra,$ra,.Lrestore-ucp_image
    move    $s3,$a0
    move    $s5,$a3
    move    $s7,$a1
    move    $k1,$a2
    move    $a3,$s3
    li      $s4,UCP_TARGET
    lw      $t8,UCP_SECOND($a3)

    li      $t0,UCP_CODE
    addiu   $t1,$t0,ucp_end-ucp_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    move    $t0,$s4
    li      $t5,128
2:  cache   0x01,0($t0)
    addiu   $t5,$t5,-1
    bnez    $t5,2b
     addiu  $t0,$t0,16
    sync
    andi    $t1,$s7,3
    beqz    $t1,4f
     move   $t6,$s4
    andi    $t1,$t1,UCP_DIRTY
    beqz    $t1,3f
     move   $t0,$t6
    li      $t0,UCP_VICTIM
    lw      $t1,0($t0)
    li      $t1,UCP_DIRTY_WORD
    b       4f
     sw     $t1,0($t0)
3:  lw      $t1,0($t0)
4:  cache   0x05,0($t6)
    nop
    nop
    nop
    mfc0    $s6,$28
    ori     $a0,$zero,1
    move    $a1,$zero
    li      $a2,0x01234567
    ori     $t7,$zero,7
    move    $t3,$zero
    move    $t4,$zero
    li      $t2,0x811c9dc5
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    move    $k0,$zero
    andi    $t9,$s7,UCP_OBSERVED
    beqz    $t9,.Loriginal
     ori    $t9,$zero,3

    /* Use the same VI line alignment and stop in the observed arms.
       Failure jumps to normal restoration before reporting no sample. */
    lw      $s0,UCP_ORIGIN($a3)
    li      $t9,UCP_CODE
    addiu   $t9,$t9,.Lrestore-ucp_image
    ori     $v1,$zero,3
    quiet_line_align $v1,$t0,$t1,$t5,$v0,1
    move    $a3,$s5
    li      $t9,UCP_CODE
    addiu   $t9,$t9,.Lpad-ucp_image+20
    accu_count_phase_jump $s0
.Lpad:
    .space  20,0
    b       .Lopen
     move   $a3,$s3

    .balign 32
.Lopen:
    mfc0    $s0,$9
    move    $t6,$s4
    ori     $t7,$zero,7
    mfc0    $s1,$9
    move    $t3,$zero
    move    $t4,$zero
    nop
    b       .Lprimes
     mfc0   $s2,$9

    /* The diagnostic padding path adds two branch/slot pairs and
       zero to five NOPs. The nominal three-NOP arm bypasses it. */
    .space  20,0
ucp_pad_end:
    b       ucp_prefix
     nop

    .balign 32
ucp_end:

ucp_first_observed:
    lw      $k0,0($t5)
ucp_indirect:
    jr      $k1
    .set pop
