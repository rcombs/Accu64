#ifndef ACCU64_LLSC_FAILURE_LAYOUT_H
#define ACCU64_LLSC_FAILURE_LAYOUT_H

#define SCF_CODE       0x801a6000
#define SCF_LIMIT      0x600
#define SCF_TARGET     0x801a2980
#define SCF_PRIMER     0xa01a2900
#define SCF_TRACE      0x801b1c00
#define SCF_SAVED      0x801b1c80
#define SCF_WRITTEN    0x5269eab4

#define SCF_HOT        1
#define SCF_SW         2
#define SCF_ORIGIN     0
#define SCF_COUNTS     4
#define SCF_RESULT_AT  44
#define SCF_RESULT     48
#define SCF_ADDRESS    52
#define SCF_WORD       56
#define SCF_LINK       60
#define SCF_LLADDR     64
#define SCF_TAGS       72
#define SCF_EDGE       80
#define SCF_GATE       88
#define SCF_RI_CLOSE   92
#define SCF_PRIME      96
#define SCF_BACKING    100
#define SCF_DONE       104
#define SCF_LIVE_BYTES 108

#endif
