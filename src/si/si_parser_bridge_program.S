#include "si_parser_rd64_layout.h"
#include "si_serial_phase.inc"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.352.si_parser_bridge,"a",@progbits
    .balign 32
    .globl si_parser_bridge_image,si_parser_bridge_end

/* a0 is the witness record, a1 the group DPC Count origin, a2 the
   requested SI_STATUS load position in the three-clock cycle. */
si_parser_bridge_image:
    li      $t0,PRB_CODE
    addiu   $t1,$t0,si_parser_bridge_end-si_parser_bridge_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    mfc0    $t0,$9
.Lquiet:
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    sltiu   $t1,$t1,192
    bnez    $t1,.Lquiet
     nop

    /* Use SIC1's modulo-six gate. The gate selects the opening
       at +8, with the LW one clock later. Positions 3,4,5 match
       the requested three-clock residues 0,1,2. */
    addiu   $a3,$a2,2
    lui     $a2,0xa480
    li      $t9,PRB_CODE
    addiu   $t9,$t9,.Lrunway-si_parser_bridge_image+20
    accu_count_phase_jump $a1
.Lrunway:
    .space 20,0
    b       .Lopen
     nop

.Lopen:
    /* Like WRL1, put the use immediately after the uncached load.
       Keep both triplets in registers until the reply is observed.
       VR4300 UM §§4.6.5 and 6.3.3. */
    si_count_taps $t0,$t1,$t2
    nop
    nop
    lw      $t3,24($a2)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    si_save_count PRB_OPEN,$t0,$t1,$t2
    si_save_count PRB_CLOSE,$t4,$t5,$t6
    sw      $t3,PRB_STATUS($a0)
    jr      $ra
     move   $v0,$zero
    .balign 32
si_parser_bridge_end:
    .set pop
