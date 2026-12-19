#ifndef ACCU64_RDP_IDLE_PAIRS_LAYOUT_H
#define ACCU64_RDP_IDLE_PAIRS_LAYOUT_H

#define DRP_CODE       0x801db000
#define DRP_CODE_BYTES 0x300
#define DRP_OPEN       0x180
#define DRP_BODY       (DRP_OPEN + 36)
#define DRP_CLOSE      (DRP_BODY + 20)
#define DRP_LINES      3
#define DRP_STAMP      0
#define DRP_OFFER      24
#define DRP_VALUE      32
#define DRP_USED       40
#define DRP_IPRE       52
#define DRP_IPOST      64
#define DRP_END        76

#define DRP_SETTLE    80

#endif
