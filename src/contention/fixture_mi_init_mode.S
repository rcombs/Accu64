#define mi_init_probe accu_mi_init_mode_mi_init_probe
#define mi_init_probe_end accu_mi_init_mode_mi_init_probe_end
#include "mi_init_mode_work.inc"

    .section .rodata.mi_length_probe,"a",@progbits
    .balign 32
    .globl accu_mi_length_probe, accu_mi_length_probe_end
accu_mi_length_probe:
    # a0 is the treatment, a1 the optional selector prearm, a2 the close
    # command, and a3 the DMEM output. Only MI is accessed while selected.
    lui   $t0,0xa430
    beq   $a1,$zero,1f
     nop
    sw    $a1,0($t0)
1:  lw    $t1,0($t0)

    # VR4300 UM §4.9 and SYNC. The ordered MI load observes the preceding
    # store. Leave the compatibility slot out of the first observation.
    sw    $a0,0($t0)
    lw    $t2,0($t0)
    nop
    nop
    nop
    nop
    lw    $t3,0($t0)

    sw    $a2,0($t0)
    lw    $t4,0($t0)
    andi  $v0,$t4,0x280
    beq   $v0,$zero,3f
     or   $t5,$t4,$zero
    sw    $a2,0($t0)
    lw    $t5,0($t0)
    andi  $v0,$t5,0x280
2:  bne   $v0,$zero,2b      # Stay resident if the gate cannot be closed.
     nop
3:  sw    $t1,0($a3)
    sw    $t2,4($a3)
    sw    $t3,8($a3)
    sw    $t4,12($a3)
    sw    $t5,16($a3)
    jr    $ra
     sync
accu_mi_length_probe_end:
