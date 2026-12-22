    .macro pack_fixed_words
    /* Two words of high halfwords, then two words of low halfwords. */
    and       $t4,$t0,$t7
    srl       $t5,$t1,16
    or        $t4,$t4,$t5
    sw        $t4,0($a3)
    and       $t4,$t2,$t7
    srl       $t5,$t3,16
    or        $t4,$t4,$t5
    sw        $t4,4($a3)
    sll       $t4,$t0,16
    andi      $t5,$t1,0xffff
    or        $t4,$t4,$t5
    sw        $t4,8($a3)
    sll       $t4,$t2,16
    andi      $t5,$t3,0xffff
    or        $t4,$t4,$t5
    sw        $t4,12($a3)
    .endm
