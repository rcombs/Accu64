    .set push
    .set noreorder
    .section .rodata.ifetch_count_two_stores,"a",@progbits
    .balign 16
    .globl cts_ops
cts_ops:
    /* CSS1's prefix has loaded the two independent sentinels before
       either slot. The destinations are the guarded words at ledger
       offsets 0 and -8. The controls use the same inputs. */
    or      $t1,$s6,$zero
    sw      $s6,16($a3)
    or      $t2,$a1,$zero
    sw      $a1,8($a3)
    .set pop
