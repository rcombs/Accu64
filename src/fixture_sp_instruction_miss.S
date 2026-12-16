#include "sp_parcel_refill_layout.h"
#include "sp_instruction_miss_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.129.sp_instruction_miss,"a",@progbits

#include "sp_instruction_clock.inc"
    .section .rodata.accu64.after_scopes.final.132.sp_instruction_parcel_edge,"a",@progbits
    .balign 32
    .globl accu_sim_prior, accu_sim_prior_end
accu_sim_prior:
    /* Replace the last eight sled NOPs in the independent predecessor arms. */
    lw      $t8,SIM_PRIOR($s0)
    mfc0    $t4,$9
    lw      $t9,0($t8)
    addu    $t9,$t9,$zero
    mfc0    $t5,$9
    sw      $t4,SIM_PRIOR+4($s0)
    sw      $t5,SIM_PRIOR+8($s0)
    sw      $t9,SIM_PRIOR+12($s0)
accu_sim_prior_end:
    .if accu_sim_prior_end - accu_sim_prior != 4 * SIM_PRIOR_WORDS
    .error "SIM predecessor must occupy exactly eight sled slots"
    .endif
    .section .rodata.accu64.after_scopes.final.136.uncached_prior_row,"a",@progbits
#include "sp_primed_sled.inc"

    .globl accu_upr_publish, accu_upr_publish_end
accu_upr_publish:
    sw      $s3,UPR_PRIME($s0)
    sw      $s5,UPR_PRIME+4($s0)
    sw      $a2,UPR_PRIME+8($s0)
    nop                         /* Installed branch to restore. */
     move   $v0,$zero
accu_upr_publish_end:
    .if accu_upr_publish_end - accu_upr_publish != 4 * UPR_PUBLISH_WORDS
    .error "UPR1 post-capture publisher size"
    .endif
    .set pop
