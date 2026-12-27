#include "rdram_parcel_yield_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.parcel_yield_image,"a",@progbits
    .balign 32
    .globl yield_observer, yield_observer_end, yield_poll_return, yield_save, yield_save_return
    .globl yield_pi_offer, yield_pi_write, yield_pi_release, yield_pi_release_return
    .globl yield_pi_delay, yield_pi_witness, yield_pi_witness_return
yield_observer:
    /* The sampled sticky SP interrupt follows the selected RSP tap. Stay
       in cached code and use Cause until that marker or a bounded timeout. */
    move    $19,$1                   /* First possible sample after END. */
1:
    mfc0    $2,$9
    mfc0    $3,$13
    mfc0    $31,$9
    andi    $3,$3,0x400
    bnez    $3,yield_poll_return
     move   $4,$11                   /* Older DPC terminal bracket opens at END. */
    subu    $3,$31,$8
    sltiu   $3,$3,3072
    bnez    $3,1b
     move   $19,$2
    move    $31,$zero
yield_poll_return:
    b       .                        /* Patched to the shared terminal poll. */
     move   $24,$9
yield_save:
    sw      $19,RPY_MARKER_LO($5)
    sw      $31,RPY_MARKER_HI($5)
yield_save_return:
    b       .                        /* Patched to the shared result stores. */
     nop
yield_pi_offer:
    lui     $3,0xa460
yield_pi_write:
    sw      $2,12($3)                /* PI_WR_LEN transfers cartridge to RDRAM. */
    jr      $ra
     nop
yield_pi_release:
yield_pi_delay:
    addiu   $2,$8,1080              /* Align the RSP with the calibrated PI tail. */
2:
    mfc0    $9,$9
    subu    $3,$9,$2
    bltz    $3,2b
     nop
    mfc0    $9,$9
    sw      $24,16($6)
yield_pi_release_return:
    b       .                        /* Patched to the original DPC offer gate. */
     sync
yield_pi_witness:
    /* PI-only calibration. After the standalone last-word access, observe
       raw MI.PI without joining the active SP or DPC completion loop.
       The Count clock is specified by VR4300 UM §6.3.3. */
    move    $18,$30                  /* Lower bound if the first sample is high. */
    lui     $3,0xa430
3:
    mfc0    $2,$9
    lw      $16,8($3)
    mfc0    $17,$9
    andi    $16,$16,0x10
    bnez    $16,4f
     nop
    subu    $16,$17,$8
    sltiu   $16,$16,8192
    bnez    $16,3b
     move   $18,$2
    move    $17,$zero
4:
    sw      $18,RPY_PI_IRQ_LO($5)
    sw      $17,RPY_PI_IRQ_HI($5)
yield_pi_witness_return:
    b       .                        /* Patched to the common marker save. */
     nop
    .balign 32
yield_observer_end:
    .set pop

#include "rdram_grant_order.h"
#define accu_first_rsp yield_template_first_rsp
#define accu_first_rsp_after yield_template_first_rsp_after
#define accu_first_rsp_before yield_template_first_rsp_before
#define accu_first_rsp_drain yield_template_first_rsp_drain
#define accu_first_rsp_end yield_template_first_rsp_end
#define accu_first_rsp_marker yield_template_first_rsp_marker
#define accu_first_rsp_offer yield_template_first_rsp_offer
#define accu_first_rsp_read yield_template_first_rsp_read
#define accu_row_cpu yield_template_row_cpu
#define accu_row_cpu_end yield_template_row_cpu_end
#define accu_row_cpu_load yield_template_row_cpu_load
#define accu_row_cpu_after_demand yield_template_row_cpu_after_demand
#define accu_row_inc_dispatch yield_template_row_inc_dispatch
#define accu_row_inc_end yield_template_row_inc_end
#define accu_row_inc_gate yield_template_row_inc_gate
#define accu_row_inc_old_end yield_template_row_inc_old_end
#define accu_row_inc_owner_length yield_template_row_inc_owner_length
#define accu_row_inc_owner_offer yield_template_row_inc_owner_offer
#define accu_row_inc_poll yield_template_row_inc_poll
#define accu_row_inc_poll_hook yield_template_row_inc_poll_hook
#define accu_row_inc_release yield_template_row_inc_release
#define accu_row_inc_save yield_template_row_inc_save
#define accu_row_inc_save_site yield_template_row_inc_save_site
#define accu_row_inc_worker yield_template_row_inc_worker

    .set push
    .set noreorder
    .set noat
    .section .rodata.parcel_yield_templates,"a",@progbits
#include "rdram_first_grant_rsp.inc"
#include "rdram_post_grant_cpu.inc"
    .set pop
