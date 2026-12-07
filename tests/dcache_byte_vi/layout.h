#pragma once

#define LINE_BYTES 16
#define CACHE_BYTES 8192
#define BEAM_LINE 200
#define OLD_TARGET 0x486bac17
#define OLD_VICTIM 0x6594ad23
#define VICTIM_TAG 0x72c14e39

#define EDGE_LO 0
#define EDGE_HI 4
#define EDGE_PREVIOUS 8
#define EDGE_CURRENT 12
#define START_COUNT 16
#define MID_COUNT 20
#define END_COUNT 24
#define SYNC_COUNT 28
#define END_LINE 32
#define VICTIM_FIRST 36
#define VICTIM_LAST 40
