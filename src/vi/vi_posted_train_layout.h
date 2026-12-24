#ifndef ACCU64_VI_POSTED_TRAIN_LAYOUT_H
#define ACCU64_VI_POSTED_TRAIN_LAYOUT_H

#define VWT_CODE       0x801a6000
#define VWT_TARGET     0x801b0800
#define VWT_VICTIM     0x801b2800
#define VWT_SINK       0x801b1030
#define VWT_ORIGIN     0x001a0000
#define VWT_VERTICAL   0x002501ff
#define VWT_CONTROL    0x00013016
#define VWT_PREPARED   0x00013012
#define VWT_MARK0      0x37ac59e1
#define VWT_MARK1      0xb4af530d
#define VWT_DIRT       0x5c828d31
#define VWT_WAIT       48000
#define VWT_AGE        512

#define VWT_PHASE      0
#define VWT_STATE      4
#define VWT_RI         8
#define VWT_BEAM       32
#define VWT_TAG        40
#define VWT_STAMP      48
#define VWT_LOADED     84
#define VWT_ECHO       88
#define VWT_SAVED_TAG  92
#define VWT_WORK_BYTES 100

#define VSD_PHASE_ORIGIN 100
#define VSD_VI_TAIL      104
#define VSD_READ_EARLY   108
#define VSD_ORDERED      112

#endif
