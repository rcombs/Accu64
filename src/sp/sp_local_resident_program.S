#include "sp_local_resident_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_local_resident,"a",@progbits
    .balign 32
    .globl rsl_cpu, rsl_slots, rsl_stores, rsl_loads, rsl_dependent, rsl_rsp
rsl_cpu:
    lui   $t4,RSL_STORED_HI
    ori   $t4,$t4,RSL_STORED_LO
    xori  $v1,$a0,0xffff
rsl_slots:
    addu  $t6,$t4,$zero         /* Optional SW one slot ahead. */
    addu  $t6,$t4,$zero         /* Optional immediate SW. */
    addu  $v1,$a0,$zero         /* LW at the same PC in both spacings. */
    xor   $v0,$a0,$a0           /* Optional immediate load use. */
    nop
    nop
    xor   $v1,$v1,$a0           /* Check the load in all arms. */
    or    $v0,$v0,$v1
    jr    $ra
     xori $v0,$v0,RSL_SIGNATURE
    .org rsl_cpu+RSL_CPU_BYTES

rsl_stores:
    sw    $t4,4($a1)
    sw    $t4,0x1004($a1)
rsl_loads:
    lw    $v1,8($a1)
    lw    $v1,0x1008($a1)
rsl_dependent:
    xor   $v0,$v1,$a0

    /* Prove entry once with a disjoint DMEM store, then execute a
       register-only loop until the CPU halts the RSP. No GPR changes. */
rsl_rsp:
    sw    $zero,RSL_RSP_MARKER($zero)
1:  b     1b
     nop
    nop
    .org rsl_rsp+RSL_RSP_BYTES
