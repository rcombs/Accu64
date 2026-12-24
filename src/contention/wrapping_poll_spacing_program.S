#include "wrapping_poll_spacing_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.wrapping_poll_spacing,"a",@progbits
    .balign 32
    .globl wpp_spacing_image,wpp_spacing_end,wpp_spacing_port,wpp_spacing_access,wpp_spacing_back
wpp_spacing_image:
    /* a0: absolute stop, a1: stamps, a2: DPC Count origin, a3: phase. */
    move    $v1,$ra
    bal     1f
     move   $v0,$zero
1:  addiu   $t9,$ra,.Lopening-1b
wpp_spacing_port:
    lui     $t2,0xa404
    addiu   $t8,$a0,-WPS_TAIL_COUNT
    accu_count_phase_jump $a2
    .rept 5
    nop
    .endr
.Lopening:
    b       .Lstamps
     nop
.Lstamps:
    /* The first read issues six CPU clocks after the opening stamp.
       The second Count read identifies the half-clock of that stamp. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    b       wpp_spacing_access
     nop

    /* Patch the back edge to enter this sled at the chosen NOP.
       The access, its dependent use and the Count check keep their PCs.
       VR4300 UM §§4.7.9 and 6.3.3 give the load interlock and Count rate. */
    .rept WPS_PAD_MAX
    nop
    .endr
wpp_spacing_access:
    lw      $t5,16($t2)
    or      $t5,$t5,$zero
    mfc0    $t3,$9
    addiu   $v0,$v0,1
    subu    $t4,$t3,$t8
wpp_spacing_back:
    bltz    $t4,wpp_spacing_access
     nop

    /* Reserve time for the longest iteration. Finish each gap at the
       same deadline using a register-only tail and then publish stamps. */
2:  mfc0    $t4,$9
    nop
    subu    $t4,$t4,$a0
    bltz    $t4,2b
     nop
    sw      $t0,WPS_OPEN($a1)
    sw      $t1,WPS_OPEN_NEXT($a1)
    jr      $v1
     sw     $t3,WPS_STOP($a1)
    .balign 32
wpp_spacing_end:
    .set pop
