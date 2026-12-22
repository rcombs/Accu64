#ifndef ACCU64_COUNT_PHASE_GATE_INC
#define ACCU64_COUNT_PHASE_GATE_INC

    /* Reduce an unsigned Count modulo three by folding even-sized groups. */
    .macro fold shift,mask
    srl     $t4,$t7,\shift
    andi    $t7,$t7,\mask
    addu    $t7,$t7,$t4
    .endm

    .macro reduce modulus
    sltiu   $t3,$t7,\modulus
    addiu   $t3,$t3,-1
    andi    $t3,$t3,\modulus
    subu    $t7,$t7,$t3
    .endm

    /* a3 carries the desired phase relative to anchor, or raw Count
       when omitted. t9 points just past five NOPs followed by a
       branch and delay slot into the Count triplet. */
    .macro accu_count_phase_jump anchor=
    /* The two Count reads are three CPU clocks apart. Compute the phase
       of the second read and select 0..5 further clocks. The fixed path
       from that read to the final opening read spans 54 clocks. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .ifnb \anchor
    nop
    ori     $t3,$zero,2
    subu    $t6,$t7,$t6
    subu    $t7,$t7,\anchor
    .else
    nop
    nop
    subu    $t6,$t7,$t6
    ori     $t3,$zero,2
    .endif
    subu    $t6,$t3,$t6
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    sll     $t7,$t7,1
    addu    $t7,$t7,$t6
    subu    $t7,$a3,$t7
    addiu   $t7,$t7,6
    reduce  6
    reduce  6
    sll     $t7,$t7,2
    subu    $t9,$t9,$t7
    jr      $t9
     nop
    .endm

#endif
