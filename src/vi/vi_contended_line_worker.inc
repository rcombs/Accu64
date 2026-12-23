#include "vi_contended_line_layout.h"
#include "cpu/count_phase_gate.inc"
#ifdef VLC_TRACE
#include "vi_bandwidth_layout.h"
#undef VLC_CODE
#define VLC_CODE VBC_CODE
#endif

    .section .rodata.vlc_image,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vlc_image, vlc_image_end, vlc_load_pc
vlc_image:
    addiu   $sp,$sp,-64
    .irp reg,0,1,2,3,4,5,6,7
    sd      $s\reg,8*\reg($sp)
    .endr
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lw      $s3,VLC_ONSET($s0)
    lw      $s4,VLC_ITERATIONS($s0)
    lw      $s5,VLC_LOADED($s0)
    li      $t0,VLC_CODE
    addiu   $t1,$t0,vlc_image_end-vlc_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

#ifdef VLC_TRACE
    /* Keep the archived per-read stores cache hits. The live metadata
       and stamps occupy one contiguous D-cache range, including the
       first match stamp written before the aperture. */
    addiu   $t0,$s0,VBC_STAMPS
    addiu   $t1,$s0,VBC_TRACE_BYTES
1:  sw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    sync
    move    $v1,$s0
#endif

    lui     $t8,0xa440
    lui     $t0,0xa470
    lw      $t0,16($t0)
    sw      $t0,VLC_RI_BEFORE($s0)
    mfc0    $a0,$9
    lui     $a1,16
    /* Bracket two successive line transitions before the active line.
       The last nonmatching read and first matching read bound each
       asynchronous VI edge. No MMIO polls follow CURRENT 160 until
       the active line and all pressure schedules have ended. */
    .macro vlc_edge target
    move    $s6,$a0
    li      $t5,\target
8:  mfc0    $t0,$9
    lw      $t1,16($t8)
    andi    $t1,$t1,1022
    mfc0    $s7,$9
    beq     $t1,$t5,9f
     subu   $t2,$s7,$a0
    sltu    $t2,$t2,$a1
    bnez    $t2,8b
     move   $s6,$t0
    b       .Lvlc_return
     move   $v0,$zero
9:
    .endm
    vlc_edge 158
    sw      $s6,VLC_EDGE158_LO($s0)
    sw      $s7,VLC_EDGE158_HI($s0)
    vlc_edge 160
#ifdef VLC_TRACE
    sw      $t0,VBC_MATCH160_OPEN($s0)
#endif

    addu    $s3,$s3,$s7
2:  mfc0    $t0,$9
    subu    $t0,$t0,$s3
    bltz    $t0,2b
     nop
    lui     $t9,VLC_CODE >> 16
    ori     $t9,$t9,(VLC_CODE & 0xffff) + (.Lvlc_phase - vlc_image)
    accu_count_phase_jump $s2
    .rept 5
    nop
    .endr
.Lvlc_phase:
    b       .Lvlc_open
     nop
.Lvlc_open:
    /* VR4300 User's Manual 6.3.3. Adjacent Count taps witness
       the actual starting half after the DPC-relative gate.
       The relocated runway reaches this tap two clocks early. */
    nop
    nop
    mfc0    $a0,$9
    mfc0    $a1,$9
    mfc0    $a2,$9
    move    $t2,$zero
    move    $t3,$zero
#ifdef VLC_TRACE
    beqz    $s5,.Lvlc_after_load
     nop
    /* traceBudget cadence. VR4300 UM §6.3.3 defines Count; this stamp
       closes the load plus its dependent XOR, followed by a cached store. */
vlc_load_pc:
    lw      $t0,0($s1)
    xor     $t3,$t3,$t0
    mfc0    $t1,$9
    sw      $t1,VBC_STAMPS($v1)
    addiu   $s4,$s4,-1
    bnez    $s4,vlc_load_pc
     addiu  $v1,$v1,4
    ori     $t2,$zero,VBC_READS
#else
    beqz    $s5,.Lvlc_after_load
     lui    $t4,0x4001
    ori     $t4,$t4,1
vlc_load_pc:
    lw      $t0,0($s1)
    xor     $t0,$t0,$t4
    or      $t3,$t3,$t0
    addiu   $s4,$s4,-1
    bnez    $s4,vlc_load_pc
     addiu  $t2,$t2,1

#endif

.Lvlc_after_load:
    mfc0    $t4,$9
    addiu   $t5,$s7,VLC_WINDOW
3:  mfc0    $t6,$9
    subu    $t7,$t6,$t5
    bltz    $t7,3b
     nop

    lui     $t8,0xa440
    lw      $t7,16($t8)
    lw      $t0,0($t8)
#ifndef VO_KEEP_SYNC
    sw      $zero,0($t8)
#endif
    sync
    lui     $t1,0xa470
    lw      $t1,16($t1)
    sw      $s6,VLC_EDGE160_LO($s0)
    sw      $s7,VLC_EDGE160_HI($s0)
    sw      $a0,VLC_OPEN0($s0)
    sw      $a1,VLC_OPEN1($s0)
    sw      $a2,VLC_OPEN2($s0)
    sw      $t4,VLC_FINISH($s0)
    sw      $t6,VLC_END($s0)
    sw      $t7,VLC_BEAM_END($s0)
    sw      $t2,VLC_COMPLETED($s0)
    sw      $t3,VLC_BAD_LOAD($s0)
    sw      $t1,VLC_RI_AFTER($s0)
    sw      $t0,VLC_CONTROL($s0)
    li      $v0,1
.Lvlc_return:
    .irp reg,0,1,2,3,4,5,6,7
    ld      $s\reg,8*\reg($sp)
    .endr
    jr      $ra
     addiu  $sp,$sp,64
    .purgem vlc_edge
    .balign 32
vlc_image_end:
    .set pop
