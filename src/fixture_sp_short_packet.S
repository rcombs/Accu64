#include "sp_short_packet_layout.h"

/* Link an overlay-local copy at the original PCR1 runtime addresses. */
#define PCR_SHORT_PACKET
#define accu_pcr_cpu accu_short_packet_cpu
#define accu_pcr_cpu_end accu_short_packet_cpu_end
#define accu_pcr_gate accu_short_packet_gate
#define accu_pcr_release accu_short_packet_release
#define accu_pcr_sled_end accu_short_packet_sled_end
#define accu_pcr_load accu_short_packet_load
#define accu_pcr_rsp accu_short_packet_rsp
#define accu_pcr_rsp_end accu_short_packet_rsp_end
#define accu_pcr_rsp_length accu_short_packet_rsp_length
#define accu_pcr_rsp_offer accu_short_packet_rsp_offer
#define accu_pcr_rsp_break accu_short_packet_rsp_break
#define accu_pcr_pre_marker accu_short_packet_pre_marker
#include "fixture_sp_parcel_refill.S"
