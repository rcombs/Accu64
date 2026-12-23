#ifndef ACCU64_ICACHE_VICTIM_PRIME_LAYOUT_H
#define ACCU64_ICACHE_VICTIM_PRIME_LAYOUT_H

#define IVP_CODE          0x801a8000
#define IVP_CODE_BYTES    0x3c0
#define IVP_TARGET        0x801a0400
#define IVP_NEAR          0x801c4400
#define IVP_FAR           0x80220400
#define IVP_LIVE          0x801b1c00
#define IVP_PAGE_PRIME    0x801a0500
#define IVP_OTHER_PRIME   0x801a0d00
#define IVP_AGE           768
#define IVP_FIRST_LINE    80
#define IVP_LAST_LINE     448
#define IVP_PAD           0x290
#define IVP_PRIME         0x2c0

#define IVP_PRIME_ADDR    0
#define IVP_PRIME_STAMPS  4
#define IVP_PRIME_RETURN  16
#define IVP_PRIME_DATA    20
#define IVP_STAMPS        24
#define IVP_BEAM          48
#define IVP_EDGE          56
#define IVP_RI            64
#define IVP_TAGS          72
#define IVP_MARKER        80
#define IVP_SAVED_TAG     84
#define IVP_SAVED_REGS    96
#define IVP_SAMPLE_BYTES  84
#define IVP_LIVE_BYTES    160

#define IVG_RUNWAY_PC     IVP_LIVE_BYTES
#define IVG_GAPS          3
#define IVG_REFERENCE_BYTES 0x200

#define DSC_WORKER_EXTRA  0x40
#define DSC_CODE_BYTES    (IVP_CODE_BYTES + DSC_WORKER_EXTRA)
#define DSC_PREP_FOLLOWER 160
#define DSC_FOLLOWER_TAGS 164
#define DSC_ORIGIN        172
#define DSC_GATE_CODE     (IVP_CODE + 0x800)
#define DSC_GATE_BYTES    0x100
#define DSC_PHASE_CODE    (IVP_CODE + 0x1000)
#define DSC_PHASE_EXTRA   0xc0
#define DSC_PHASE_BYTES   (IVP_CODE_BYTES + DSC_PHASE_EXTRA)

#define IBW_WARM_WORD     176
#define IBW_COUNT_SAMPLE  180

#endif
