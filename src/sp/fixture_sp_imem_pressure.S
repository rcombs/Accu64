/* Keep the CPU and RSP sampler copies in the SMP1 overlay. */
#define SCA_CPU_IMAGE_ONLY
#define accu_sustained_cpu accu_smp_cpu
#define accu_sustained_end_age accu_smp_end_age
#define accu_sustained_pre_age accu_smp_pre_age
#define accu_sustained_sp_age accu_smp_sp_age
#define accu_sca_warm_limit accu_smp_warm_limit
#define accu_sca_warm_first accu_smp_warm_first
#define accu_sca_pre_gate_slot accu_smp_pre_gate_slot
#define accu_sca_release_gate_slot accu_smp_release_gate_slot
#define accu_sca_prepare_loop accu_smp_prepare_loop
#define accu_sca_load_group accu_smp_load_group
#define accu_sca_repeat_loop accu_smp_repeat_loop
#define accu_sca_save_cpu accu_smp_save_cpu
#define accu_sca_cpu_padding accu_smp_cpu_padding
#include "rdp/rdp_sustained_rsp_program.S"

#define accu_rws_rsp accu_smp_rsp
#define accu_rws_rsp_end accu_smp_rsp_end
#define accu_rws_issue accu_smp_issue
#define accu_rws_break accu_smp_break
#define accu_rws_poll accu_smp_poll
#define accu_rws_after_pad accu_smp_after_pad
#define accu_rws_advance accu_smp_advance
#include "sp_imem_pressure_layout.h"
#define RWS_DESTINATION_ARG SIP_DEST_ARG
#define RWS_PROOF_LOCAL SIP_PROOF_LOCAL
#include "fixture_sp_row_width.S"
