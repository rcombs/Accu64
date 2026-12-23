#ifndef ACCU64_VI_AA_WORD_LAYOUT_H
#define ACCU64_VI_AA_WORD_LAYOUT_H

#include "vi_aa_admission_layout.h"

/* The new worker keeps the existing beam/prime prefix and live view. */
#define VAW_OPEN VAA_SAMPLE_BYTES
#define VAW_CLOSE (VAW_OPEN + 12)
#define VAW_PHASE (VAW_CLOSE + 12)
#define VAW_ORIGIN (VAW_PHASE + 4)
#define VAW_RI_BEFORE (VAW_ORIGIN + 4)
#define VAW_RI_AFTER (VAW_RI_BEFORE + 12)
#define VAW_WORK_BYTES (VAW_RI_AFTER + 12)

#endif
