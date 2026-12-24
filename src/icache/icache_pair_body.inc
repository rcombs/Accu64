/* Shared timed instruction sequence. The caller fixes its placement. */
    .macro accu_icache_pair opening,pair,close
\opening:
    mfc0  $t0,$9
    nop
    nop
\pair:
    jalr  $a0
     nop
    jalr  $a1
     nop
    addiu $t6,$t6,-1
    bnez  $t6,\pair
     nop
\close:
    mfc0  $t2,$9
    .endm
