#include "nested_exception_layout.h"

    .set noreorder
    .set noat
    .section .text.nested_exception_vector,"ax",@progbits
    .globl accu_nested_exception_vector
    .ent accu_nested_exception_vector
accu_nested_exception_vector:
    /* k1 already identifies the vector. Capture the guest link before the
     * common recovery path can use it. No guest stack or GPR is touched. */
    lui     $k0,%hi(NEC_RA_UNCACHED)
    sd      $ra,%lo(NEC_RA_UNCACHED)($k0)
    j       semantic_exception_vector
     nop
    .end accu_nested_exception_vector
