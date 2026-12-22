#include "dirty_walk_line_layout.h"

#define IPD_LINE_CROSSING
#define ipd_image dlc_image
#define ipd_body dlc_body
#define ipd_close dlc_close
#define ipd_end dlc_end
#include "interleaved_dirty_walk_program.S"
