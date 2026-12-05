    /* Warm the fixed Count/JALR body and its continuation. Both target
       neighbors, including the last slot's return delay word, stay hot. */
    .macro accu_ifetch_prime
    lui   $t3,%hi(accu_ifetch_count_start)
    addiu $t3,$t3,%lo(accu_ifetch_count_start)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    cache 0x10,-32($a0)
    cache 0x14,-32($a0)
    cache 0x10,32($a0)
    cache 0x14,32($a0)
    cache 0x10,0($a0)
    bnez  $a2,.Lmeasure\@
     nop
    cache 0x14,0($a0)
.Lmeasure\@:
    sync
    .endm
