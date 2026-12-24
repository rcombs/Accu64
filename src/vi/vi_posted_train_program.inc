#include "vi_posted_train_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .macro vwt_restore
    mfc0    $t0,$9
    lw      $t1,16($a2)
    mfc0    $t2,$9
    sw      $t0,VWT_RI+12($s0)
    sw      $t2,VWT_RI+16($s0)
    sw      $t1,VWT_RI+20($s0)
    lw      $t0,16($s3)
    sw      $t0,VWT_BEAM+4($s0)
    cache   0x05,0($s1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,VWT_TAG+4($s0)
    lw      $t0,VWT_SAVED_TAG($s0)
    lw      $t1,VWT_SAVED_TAG+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s6,40($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .endm

    .globl vwt_image, vwt_body, vwt_feed, vwt_end, vwt_warm_limit, vwt_read_open
    .globl vwt_tag_wait, vwt_phase_gate, vwt_phase_gate_end
vwt_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s6,40($sp)
    move    $s0,$a0
    li      $s1,VWT_TARGET
    li      $s2,VWT_SINK
    lui     $s3,0xa440
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,VWT_SAVED_TAG($s0)
    sw      $t1,VWT_SAVED_TAG+4($s0)

    li      $t0,VWT_CODE
vwt_warm_limit:
    addiu   $t1,$t0,vwt_end-vwt_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $t0,0($s2)
    lw      $t3,VWT_STATE($s0)
    sltiu   $t0,$t3,2
    bnez    $t0,2f
     move   $t1,$s1
    li      $t1,VWT_VICTIM
2:  xori    $t0,$t3,3
    bnez    $t0,3f
     lui    $t2,VWT_DIRT >> 16
    ori     $t2,$t2,VWT_DIRT & 0xffff
    sw      $t2,0($t1)
    b       4f
     nop
3:  lw      $t2,0($t1)
4:  cache   0x05,0($s1)
vwt_tag_wait:
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,VWT_TAG($s0)
    lw      $t0,16($s3)
    sw      $t0,VWT_BEAM($s0)

    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
5:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,6f
     and    $t7,$t6,$t9
    bnez    $t7,7f
     nop
6:  subu    $t7,$t3,$t8
    bltz    $t7,5b
     move   $t5,$t6
    /* Preserve timings on engines with a static bank bit. Missing edge
       stamps exclude these visits from the refresh-phase grade. */
    b       8f
     sw     $t6,VWT_RI+8($s0)
7:  sw      $t2,VWT_RI($s0)
    sw      $t3,VWT_RI+4($s0)
    sw      $t6,VWT_RI+8($s0)
8:  addiu   $t3,$t3,VWT_AGE
    lw      $a3,VWT_PHASE($s0)
    li      $s6,VWT_VERTICAL
    li      $v0,VWT_ORIGIN
    li      $a0,VWT_CONTROL
    li      $a1,VWT_MARK0
    li      $v1,VWT_MARK1
    li      $t1,0x0c150c15
    sync
9:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,9b
     nop

    li      $t9,VWT_CODE
    addiu   $t9,$t9,.Lvwt_runway-vwt_image+20
vwt_phase_gate:
    accu_count_phase_jump
vwt_phase_gate_end:
.Lvwt_runway:
    .rept 5
    nop
    .endr
    b       .Lvwt_open
     nop
    .balign 32
.Lvwt_open:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
vwt_body:
    /* Store slots 0, 4, 8, 10, 12 | 15, 17, 24 | 32, 42, 46, 48, 50.
       The write buffer can absorb uncached stores and dirty victims
       (VR4300 UM §§4.9, 11.3.2). Count stamps retain admission
       intervals. The uncached CONTROL read provides a separate drain
       witness (§9.3). No trace writes enter either aperture. */
    sw      $v0,0x04($s3)
    ori     $t0,$zero,320
    nop
    nop
    sw      $t0,0x08($s3)
    lui     $t0,0x03e5
    ori     $t0,$t0,0x2239
    nop
    sw      $t0,0x14($s3)
    ori     $t0,$zero,525
    sw      $t0,0x18($s3)
    ori     $t0,$zero,3093
    sw      $t0,0x1c($s3)
    mfc0    $s4,$9
    nop
    sw      $t1,0x20($s3)
    nop
    sw      $zero,0x24($s3)
    .rept 5
    nop
    .endr
vwt_feed:
    lw      $s6,0($s1)
    sw      $s6,0x28($s3)
    mfc0    $t8,$9
    lui     $t0,0x000e
    ori     $t0,$t0,0x0204
    .rept 4
    nop
    .endr
    sw      $t0,0x2c($s3)
    ori     $t0,$zero,1023
    .rept 8
    nop
    .endr
    sw      $t0,0x0c($s3)
    ori     $t0,$zero,512
    nop
    nop
    sw      $t0,0x30($s3)
    ori     $t0,$zero,1024
    sw      $t0,0x34($s3)
    nop
    sw      $a0,0x00($s3)
    mfc0    $t9,$9
    sw      $a1,0($s2)
    sw      $v1,4($s2)
vwt_read_open:
    mfc0    $a3,$9
    lw      $t1,0($s3)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sync
    mfc0    $t3,$9

    sw      $t5,VWT_STAMP($s0)
    sw      $t6,VWT_STAMP+4($s0)
    sw      $t7,VWT_STAMP+8($s0)
    sw      $s4,VWT_STAMP+12($s0)
    sw      $t8,VWT_STAMP+16($s0)
    sw      $t9,VWT_STAMP+20($s0)
    sw      $a3,VWT_STAMP+24($s0)
    sw      $t2,VWT_STAMP+28($s0)
    sw      $t3,VWT_STAMP+32($s0)
    sw      $s6,VWT_LOADED($s0)
    sw      $t1,VWT_ECHO($s0)

    vwt_restore
    .balign 32
vwt_end:

    /* These tails follow literal prefixes of the warmed VWT image. The
       issue-only copy stops at the same Count PC as the intact read. */
    .macro vsd_close ordered
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    .if !\ordered
    lw      $t1,0($s3)       /* Settle the prefix after the closing triplet. */
    .endif
    sw      $t5,VWT_STAMP($s0)
    sw      $t6,VWT_STAMP+4($s0)
    sw      $t7,VWT_STAMP+8($s0)
    sw      $t2,VWT_STAMP+12($s0)
    sw      $t3,VWT_STAMP+16($s0)
    sw      $t4,VWT_STAMP+20($s0)
    .if \ordered
    sw      $a3,VWT_STAMP+24($s0)
    .endif
    sw      $s6,VWT_LOADED($s0)
    sw      $t1,VWT_ECHO($s0)
    vwt_restore
    .endm

    .globl vsd_cut, vsd_cut_end, vsd_read, vsd_read_end
vsd_cut:
    vsd_close 0
vsd_cut_end:
vsd_read:
    mfc0    $a3,$9
    lw      $t1,0($s3)
    or      $t1,$t1,$zero
    vsd_close 1
vsd_read_end:

    .globl vsd_release_prepare, vsd_release_gate, vsd_release_gate_end
vsd_release_prepare:
    lw      $k0,VSD_PHASE_ORIGIN($s0)
    lui     $k1,0xa430          /* MI_VERSION observer base */
vsd_release_gate:
    accu_count_phase_jump $k0
vsd_release_gate_end:

    .globl vsd_release_tail, vsd_release_branch, vsd_release_read
    .globl vsd_release_echo, vsd_release_end, vsd_release_mi
vsd_release_tail:              /* First slot after the second cached store. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t4,$9
vsd_release_branch:
    b       .Lvsd_release_pre
     nop
    .space  (61 - 6) * 4       /* Landing PC selects the delay through NOPs. */
.Lvsd_release_pre:
    mfc0    $v0,$9
    nop
    nop
vsd_release_read:              /* Same stamp/LW PCs as the VSD1 64-clock arm. */
    mfc0    $a3,$9
vsd_release_echo:
    lw      $t1,0($s3)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $a0,$9
    sync
    mfc0    $a1,$9

    sw      $t5,VWT_STAMP($s0)
    sw      $t6,VWT_STAMP+4($s0)
    sw      $t7,VWT_STAMP+8($s0)
    sw      $t2,VWT_STAMP+12($s0)
    sw      $t3,VWT_STAMP+16($s0)
    sw      $a0,VWT_STAMP+20($s0)
    sw      $t0,VWT_STAMP+24($s0)
    sw      $t4,VWT_STAMP+28($s0)
    sw      $a3,VWT_STAMP+32($s0)
    sw      $s6,VWT_LOADED($s0)
    sw      $t1,VWT_ECHO($s0)
    sw      $t9,VSD_VI_TAIL($s0)
    sw      $v0,VSD_READ_EARLY($s0)
    sw      $a1,VSD_ORDERED($s0)
    vwt_restore
vsd_release_end:
vsd_release_mi:
    lw      $t1,4($k1)
    .set pop
