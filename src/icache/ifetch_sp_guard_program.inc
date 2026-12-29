#include "ifetch_sp_guard_layout.h"
#include "cpu/count_phase_gate.inc"

    .balign 32
    .globl sgr_image, sgr_image_end, sgr_arm_store, sgr_store, sgr_next, sgr_read_base
    .globl sgr_read_ops, sgr_vi_base, sgr_before, sgr_probe
sgr_image:
    lui     $t0,SGR_CODE>>16
    ori     $t0,$t0,SGR_CODE & 0xffff
    addiu   $t1,$t0,sgr_image_end-sgr_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $t2,SGR_COLD($a0)
    beqz    $t2,2f
     lui    $t0,SGR_CODE>>16
    ori     $t0,$t0,(SGR_CODE & 0xffff)+(sgr_next-sgr_image)
    cache   0x10,0($t0)
2:  sync
    /* Match refresh_pause_guard's consecutive full-word samples,
       including the enable check and Count deadline on every read. */
    lui     $t0,0xa470
    lui     $t3,1
    lui     $t4,2
    mfc0    $t5,$9
    sw      $t5,SGR_POLL_OPEN($a0)
    move    $t6,$t5
    lw      $t1,16($t0)
.Lsgr_poll:
    mfc0    $t7,$9
    lw      $t2,16($t0)
    mfc0    $t8,$9
    subu    $t9,$t8,$t5
    sltiu   $v0,$t9,SGR_POLL_LIMIT
    beqz    $v0,.Lsgr_no_edge
     and    $v0,$t2,$t4
    beqz    $v0,.Lsgr_no_edge
     xor    $v0,$t2,$t1
    and     $v0,$v0,$t3
    beqz    $v0,.Lsgr_keep_polling
     and    $v0,$t2,$t3
    bnez    $v0,.Lsgr_found
     nop
.Lsgr_keep_polling:
    move    $t6,$t7
    b       .Lsgr_poll
     move   $t1,$t2
.Lsgr_found:
    sw      $t2,SGR_POLL_LAST($a0)
    sw      $t6,SGR_EDGE_OPEN($a0)
    sw      $t8,SGR_EDGE_CLOSE($a0)
    lw      $t3,SGR_WORD($a0)
    bne     $t2,$t3,.Lsgr_rejected
     move   $t2,$zero
    move    $v0,$t6
    subu    $t9,$t8,$t6
    sltiu   $t9,$t9,161
    beqz    $t9,.Lsgr_rejected
     move   $t2,$zero
    addiu   $t7,$t8,SGR_SETTLE
3:  mfc0    $t9,$9
    subu    $t9,$t9,$t7
    bltz    $t9,3b
     nop
    lw      $t1,16($t0)
    sw      $t1,SGR_ENABLED($a0)
    bne     $t1,$t3,.Lsgr_rejected
     lui    $t3,2
sgr_arm_store:
    sw      $t1,0($a1)           /* NOP in the automatic twin. */
    xor     $t1,$t1,$t3
    move    $a1,$v0
sgr_read_base:
    move    $v0,$zero
    lui     $t9,SGR_CODE>>16
    ori     $t9,$t9,(SGR_CODE & 0xffff)+(.Lsgr_runway-sgr_image)+20
    accu_count_phase_jump $a2
    .balign 32
.Lsgr_runway:
    .rept 5
    nop
    .endr
    b       .Lsgr_open
     nop
.Lsgr_open:
    /* VR4300 UM §6.3.3. Recover the Count half before the guard.
       The write-only visit checks this path through the write stamp. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    .rept 4
    nop
    .endr
    mfc0    $t5,$9

    /* The seven runway words and nine opening words put the
       eight-word refresh_pause_guard sequence on its own line. */
    mfc0    $t2,$9
    subu    $v1,$t2,$a1
    sltiu   $v1,$v1,512
    beqz    $v1,.Lsgr_rejected
     nop
sgr_store:
    sw      $t1,16($t0)         /* NOP in the automatic twin. */
    sync                       /* VR4300 UM §3.1: SYNC is a NOP. */
    mfc0    $t6,$9
sgr_next:
    /* One load and its closing triplet are installed in this runway.
       Earlier words occupy the programmed gap without issuing requests. */
    .rept 2*SGR_GAP_MAX+SGR_TAP_WORDS
    nop
    .endr

    /* The second read is independent of the first one's selected slot.
       Keep the first value and all stamps in registers until both return. */
    addiu   $a3,$t6,SGR_SECOND_AGE
.Lsgr_wait:
    mfc0    $a1,$9
    subu    $a2,$a1,$a3
    bltz    $a2,.Lsgr_wait
     nop
    lw      $v1,16($t0)
    or      $v1,$v1,$zero
    mfc0    $a2,$9
    sw      $t3,SGR_OPEN($a0)
    sw      $t4,SGR_OPEN+4($a0)
    sw      $t5,SGR_OPEN+8($a0)
    sw      $t2,SGR_SW_OPEN($a0)
    sw      $t6,SGR_SW_CLOSE($a0)
    sw      $t1,SGR_FIRST_BEFORE($a0)
    sw      $t7,SGR_FIRST_CLOSE($a0)
    sw      $t8,SGR_FIRST_CLOSE+4($a0)
    sw      $t9,SGR_FIRST_CLOSE+8($a0)
    sw      $v0,SGR_FIRST_WORD($a0)
    sw      $a1,SGR_SECOND_OPEN($a0)
    sw      $a2,SGR_SECOND_CLOSE($a0)
    sw      $v1,SGR_SECOND_WORD($a0)
    jr      $ra
     ori    $v0,$zero,1
.Lsgr_rejected:
    sw      $t2,SGR_SW_OPEN($a0)
    jr      $ra
     move   $v0,$zero
.Lsgr_no_edge:
    sw      $t2,SGR_POLL_LAST($a0)
    sw      $t6,SGR_EDGE_OPEN($a0)
    sw      $t8,SGR_EDGE_CLOSE($a0)
    jr      $ra
     move   $v0,$zero
    .balign 32
sgr_image_end:
sgr_read_ops:
    lw      $v0,16($t0)          /* RI_REFRESH */
    lw      $v0,12($t0)          /* RI_SELECT */
    lw      $v0,8($v0)           /* VI_WIDTH, with sgr_vi_base installed. */
    nop                         /* Write-only Count-half witness. */
sgr_vi_base:
    lui     $v0,0xa440
sgr_before:
    mfc0    $t1,$9
sgr_probe:
    nop                         /* Patched to the selected sgr_read_ops word. */
    or      $v0,$v0,$zero        /* Depend on the returned word before stamping. */
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
