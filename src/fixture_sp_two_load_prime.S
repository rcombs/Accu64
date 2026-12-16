#include "sp_parcel_refill_layout.h"
#include "sp_two_load_prime_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.sp_two_load_prime_images,"a",@progbits

#define accu_sim_cpu accu_tlp_cpu
#define accu_sim_cpu_end accu_tlp_cpu_end
#define accu_sim_gate accu_tlp_gate
#define accu_sim_release accu_tlp_release
#define accu_sim_sled_end accu_tlp_sled_end
#define accu_sim_branch accu_tlp_branch
#define accu_sim_return accu_tlp_return
#define accu_sim_target accu_tlp_target
#define accu_sim_target_end accu_tlp_target_end
#define accu_sim_load accu_tlp_load
#define accu_sim_after_capture accu_tlp_after_capture
#define accu_sim_restore accu_tlp_restore
#define accu_sim_spare accu_tlp_spare
#define SIM_WARM_PRIOR
#include "sp_instruction_clock.inc"
#undef SIM_WARM_PRIOR

#define accu_upr_sled accu_tlp_sled
#define accu_upr_sled_end accu_tlp_sled_patch_end
#define accu_upr_prime_base accu_tlp_prime_base
#define accu_upr_prime_lw accu_tlp_prime_lw
#define accu_upr_prior_lw accu_tlp_second_lw
#define accu_upr_ori accu_tlp_ori
#include "sp_primed_sled.inc"

    .globl accu_tlp_publish, accu_tlp_publish_end, accu_tlp_resume_jump
accu_tlp_publish:
    sw      $s3,UPR_PRIME($s0)
    sw      $s5,UPR_PRIME+4($s0)
    sw      $a2,UPR_PRIME+8($s0)
    /* After the measurements, check all installed lines from release
       through the I-conflict return, including the whole delay sled. */
    lw      $t2,TLP_I_FIRST($s0)
    lw      $t3,TLP_I_LAST($s0)
    move    $t4,$zero
    lui     $t6,0x1fff
    ori     $t6,$t6,0xffff
    li      $t7,-256
    li      $t8,-64
1:  cache   0x04,0($t2)
    and     $t5,$t2,$t6
    srl     $t5,$t5,4
    and     $t5,$t5,$t7
    mfc0    $t0,$28
    ori     $t5,$t5,0x80
    and     $t0,$t0,$t8
    xor     $t0,$t0,$t5
    sltu    $t0,$zero,$t0
    sll     $t4,$t4,1
    or      $t4,$t4,$t0
    bne     $t2,$t3,1b
     addiu  $t2,$t2,32
    sw      $t4,TLP_I_MISSING($s0)
accu_tlp_resume_jump:
    nop                         /* Install a branch to the original restore. */
     move   $v0,$zero
accu_tlp_publish_end:

#define PARCEL_RSP_START accu_tlp_rsp
#define PARCEL_RSP_END accu_tlp_rsp_end
#define PARCEL_RSP_LENGTH accu_tlp_rsp_length
#define PARCEL_RSP_OFFER accu_tlp_rsp_offer
#define PARCEL_RSP_BREAK accu_tlp_rsp_break
#define PARCEL_RSP_PRE_MARKER accu_tlp_rsp_pre_marker
#include "sp_parcel_worker.inc"
    .set pop
