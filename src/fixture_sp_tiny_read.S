/* Give each overlay its own linked copy. A shared linked image would
 * promote it to the resident executable. Both runtime images remain
 * byte-identical to the corresponding RWS1 template. */
#define SCA_CPU_IMAGE_ONLY
#define accu_sustained_cpu accu_tiny_cpu
#define accu_sustained_end_age accu_tiny_end_age
#define accu_sustained_pre_age accu_tiny_pre_age
#define accu_sustained_sp_age accu_tiny_sp_age
#define accu_sca_warm_limit accu_tiny_warm_limit
#define accu_sca_warm_first accu_tiny_warm_first
#define accu_sca_pre_gate_slot accu_tiny_pre_gate_slot
#define accu_sca_release_gate_slot accu_tiny_release_gate_slot
#define accu_sca_prepare_loop accu_tiny_prepare_loop
#define accu_sca_load_group accu_tiny_load_group
#define accu_sca_repeat_loop accu_tiny_repeat_loop
#define accu_sca_save_cpu accu_tiny_save_cpu
#define accu_sca_cpu_padding accu_tiny_cpu_padding
#include "rdp_sustained_rsp_program.S"

#define accu_rws_rsp accu_tiny_rsp
#define accu_rws_rsp_end accu_tiny_rsp_end
#define accu_rws_issue accu_tiny_issue
#define accu_rws_break accu_tiny_break
#define accu_rws_poll accu_tiny_poll
#define accu_rws_after_pad accu_tiny_after_pad
#define accu_rws_advance accu_tiny_advance
#include "fixture_sp_row_width.S"
