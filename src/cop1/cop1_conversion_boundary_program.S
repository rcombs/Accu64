/* Share ICT1's fixed loop and Count positions with a common untimed preload. */
#define GCI_CONVERSION_BOUNDARY
#define gci_image cbs_image
#define gci_open cbs_open
#define gci_body cbs_body
#define gci_close cbs_close
#include "cop1_grouped_interlocks_program.S"
