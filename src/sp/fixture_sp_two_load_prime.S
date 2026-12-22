#include "sp_parcel_refill_layout.h"
#include "sp_two_load_prime_layout.h"
#include "sp_page_first_grant_layout.h"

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

    .balign 4
    .globl accu_pfg_prime, accu_pfg_prime_end, accu_pfg_prime_return, accu_pfg_prime_timeout
accu_pfg_prime:
    /* The beam and predecessor pointer are already captured. Touch the
     * private report lines before the primer, then keep the CPU on cache. */
    lw      $a0,PFG_PRIOR($s0)
    lw      $a1,PFG_OFFER_HI($s0)
    lw      $a2,PFG_IDLE_HI($s0)
    addiu   $t5,$t3,PCR_RELEASE_AGE-PFG_PRIMER_LEAD
1:  mfc0    $t8,$9
    subu    $t4,$t8,$t5
    bltz    $t4,1b
     nop
    ori     $t6,$zero,PFG_PRIMER_LOCAL
    sw      $t6,0($t7)
    sw      $a0,4($t7)
    sync
    ori     $t6,$zero,7
    mfc0    $t8,$9
    sw      $t6,8($t7)
    sync
    mfc0    $t9,$9
    sw      $t8,PFG_OFFER_LO($s0)
    sw      $t9,PFG_OFFER_HI($s0)
    move    $v0,$zero
    move    $v1,$zero
    addiu   $t5,$t3,PCR_RELEASE_AGE-64
2:  mfc0    $t8,$9
    lw      $t4,24($t7)
    mfc0    $t9,$9
    beqz    $t4,3f
     subu   $a3,$t9,$t5
    move    $v0,$t8
    bltz    $a3,2b
     move   $v1,$t9
accu_pfg_prime_timeout:
    nop                         /* Install a branch to the original restore. */
     ori    $v0,$zero,2
3:  sw      $v0,PFG_BUSY_LO($s0)
    sw      $v1,PFG_BUSY_HI($s0)
    sw      $t8,PFG_IDLE_LO($s0)
    sw      $t9,PFG_IDLE_HI($s0)
    lw      $t4,4($t7)
    sw      $t4,PFG_PRIMER_CURSOR($s0)
accu_pfg_prime_return:
    nop                         /* Install a branch to the original release gate. */
     addiu  $t1,$t3,PCR_RELEASE_AGE
accu_pfg_prime_end:

#define PARCEL_RSP_START accu_tlp_rsp
#define PARCEL_RSP_END accu_tlp_rsp_end
#define PARCEL_RSP_LENGTH accu_tlp_rsp_length
#define PARCEL_RSP_OFFER accu_tlp_rsp_offer
#define PARCEL_RSP_BREAK accu_tlp_rsp_break
#define PARCEL_RSP_PRE_MARKER accu_tlp_rsp_pre_marker
#include "sp_parcel_worker.inc"
    .set pop
