#include "vi_aa_bend_layout.h"

    .globl vab_start, vab_gate, vab_record, vab_first_only, vab_probe, vab_spacer, vab_end
vab_start:
    /* This entry follows the common I-cache warm loop. Keep the trace
       and all saved registers resident independently of caller indices. */
    .irp offset,0,16,32,48,64,80,96,112,128,144,160,176,192,208
    lw      $t0,\offset($a0)
    .endr
    .irp reg,0,1,2,3,4,5,6,7
    sd      $s\reg,VAB_SAVE+8*\reg($a0)
    .endr
    b       vrd_start
     nop

vab_gate:
    /* The same-page prime on the preceding line used the probe
       port. Before the shared VAW1 gate, select the first read
       and compute the independent deadline for the probe. */
    lui     $s0,0x2000
    or      $s0,$a1,$s0
    lw      $s1,VAB_PROBE_AGE($a0)
    lw      $s2,VAB_PAIR($a0)
    lw      $a1,VAB_FIRST_PORT($a0)
    addu    $s1,$s1,$t4
    b       vaw_gate
     addiu  $s1,$s1,-4

vab_record:
    /* This entry is three clocks after the first retirement stamp.
       If that read used the remaining slack, its final close stamp
       is also the probe's opening stamp. The dedicated probe LW
       remains the same on the deadline and overdue paths. */
    mfc0    $t5,$9
    subu    $t8,$t4,$s1
    bgez    $t8,vab_probe
     mfc0   $t6,$9
    move    $s2,$zero
.Lvab_wait:
    /* The deadline tests the first Count read. The last opening
       stamp is four Count ticks later. If the first load returns
       late, the first poll can already be past the deadline. */
    mfc0    $s3,$9
    nop
    nop
    mfc0    $s4,$9
    subu    $t8,$s3,$s1
    bltz    $t8,.Lvab_wait
     nop
    nop
    mfc0    $s5,$9
vab_probe:
    lw      $a2,0($s0)
    or      $a2,$a2,$zero
    mfc0    $s6,$9
    nop
    nop
    mfc0    $s7,$9
    nop
    nop
    mfc0    $a1,$9
    beqz    $s2,.Lvab_save_probe
     nop
    move    $s3,$t4
    move    $s4,$t5
    move    $s5,$t6
.Lvab_save_probe:
    sw      $s3,VAB_PROBE_STAMPS+0($a0)
    sw      $s4,VAB_PROBE_STAMPS+4($a0)
    sw      $s5,VAB_PROBE_STAMPS+8($a0)
    sw      $s6,VAB_PROBE_STAMPS+12($a0)
    sw      $s7,VAB_PROBE_STAMPS+16($a0)
    sw      $a1,VAB_PROBE_STAMPS+20($a0)
    sw      $a2,VAB_PROBE_VALUE($a0)
    b       .Lvab_save_first
     nop
vab_first_only:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
.Lvab_save_first:
    sw      $t0,VAW_OPEN($a0)
    sw      $t1,VAW_OPEN+4($a0)
    sw      $t2,VAW_OPEN+8($a0)
    sw      $t4,VAW_CLOSE($a0)
    sw      $t5,VAW_CLOSE+4($a0)
    sw      $t6,VAW_CLOSE+8($a0)
    sw      $t3,VAA_VALUE($a0)
    lui     $t8,0xa470
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t2,$9
    sw      $t0,VAW_RI_AFTER($a0)
    sw      $t1,VAW_RI_AFTER+4($a0)
    sw      $t2,VAW_RI_AFTER+8($a0)
    lui     $t8,0xa440
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t2,$9
    sw      $t0,VAA_RETURN_LO($a0)
    sw      $t1,VAA_RETURN_VI($a0)
    sw      $t2,VAA_RETURN_HI($a0)
    move    $t0,$v0
    .irp reg,0,1,2,3,4,5,6,7
    ld      $s\reg,VAB_SAVE+8*\reg($a0)
    .endr
    jr      $t0
     move   $v0,$zero

    .balign 32
vab_end:
vab_spacer:
    or      $t3,$zero,$zero
