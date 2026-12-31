#include "ifetch_count_reset_layout.h"

    .set noreorder
    .section .rodata.accu64.after_scopes.final.999.zz_sp_immediate,"a",@progbits
    .globl sli_runner_ops

/* The first closing tap uses a0, leaving both loop pointers live.
   The SCR spill stores them only after the closing triplet. */
sli_runner_ops:
    mfc0 $a0,$9
    sw   $a0,SCR_CLOSE($s0)
    sw   $t6,SCR_MARKER($s0)
    sw   $t2,SCR_COPY($s0)
