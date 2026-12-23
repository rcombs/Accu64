#ifndef ACCU64_VI_AA_ROW_LAYOUT_H
#define ACCU64_VI_AA_ROW_LAYOUT_H

#include "vi_aa_word_layout.h"

#define VRD_LATE VAW_WORK_BYTES
#define VRD_PRIME_EDGE (VRD_LATE + 4)
#define VRD_PRIME_OPEN (VRD_PRIME_EDGE + 8)
#define VRD_PRIME_RI (VRD_PRIME_OPEN + 12)
#define VRD_WORK_BYTES (VRD_PRIME_RI + 12)
#define VRD_PRIME_AGE 96

#endif
