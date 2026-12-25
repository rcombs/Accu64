/* Shared timed instruction sequence. The caller fixes its placement. */
    .macro accu_icache_pair opening,pair,close,return_stamp=0
\opening:
    mfc0  $t0,$9
    nop
    nop
\pair:
    jalr  $a0
     nop
    jalr  $a1
     nop
    .if \return_stamp
    /* One pair. The adjacent reads resolve B's return independently
       of CLOSE and preserve every timed instruction address. */
    mfc0  $s1,$9
    mfc0  $ra,$9
    addiu $t6,$t6,-1
    .else
    addiu $t6,$t6,-1
    bnez  $t6,\pair
     nop
    .endif
\close:
    mfc0  $t2,$9
    .endm
