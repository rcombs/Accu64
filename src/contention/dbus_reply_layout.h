#ifndef ACCU64_DBUS_REPLY_LAYOUT_H
#define ACCU64_DBUS_REPLY_LAYOUT_H

#define DBR_CODE             0x801a8000
#define DBR_ISSUE_AGE         104
#define DBR_BANK_SETTLE       128
#define DBR_CPU_TAG           0x220
#define DBR_DMA_LOCAL         0x240
#define DBR_RESULT            0x260
#define DBR_RSP_ENTRY         0x680
#define DBR_RSP_PRE           0x100
#define DBR_RSP_POST          0x104
#define DBR_TIMEOUT           2048

#define DBR_TARGET            0
#define DBR_ORIGIN            4
#define DBR_PHASE             8
#define DBR_RELEASE           12
#define DBR_PTR               16
#define DBR_TAG               20
#define DBR_DELAY             24
#define DBR_CAL               28
#define DBR_EDGE              32
#define DBR_BANK              40
#define DBR_PRIME             44
#define DBR_LAUNCH            56
#define DBR_GATE              64
#define DBR_EARLY_HI          76
#define DBR_NEAR              80
#define DBR_OPEN              88
#define DBR_CLOSE             100
#define DBR_POST              112
#define DBR_CAUSE             120
#define DBR_VALUE             128
#define DBR_IRQ               132
#define DBR_DONE              140
#define DBR_RELEASE_TAPS      144
#define DBR_BYTES             156

#endif
