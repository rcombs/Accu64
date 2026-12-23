/* Keep sync through blank in the repeated-field capture. The original
 * 2717 worker still stops immediately after its single aperture. */
#define VO_KEEP_SYNC
#define vlc_image vp_image
#define vlc_image_end vp_image_end
#define vlc_load_pc vp_load_pc
#include "vi_contended_line_worker.inc"
