#ifndef ACCU64_CLEAN_SW_RETURN_LAYOUT_H
#define ACCU64_CLEAN_SW_RETURN_LAYOUT_H

#define CSW_CODE       0x801a6000
#define CSW_LIVE       0x801b1c00
#define CSW_DEMAND     0x801bc200
#define CSW_ALIAS      0x2000
#define CSW_PRIME      0x300
#define CSW_PRIME_WORD 0xd30a6731
#define CSW_LINES      32
#define CSW_LINE_BYTES 16
#define CSW_AGE        640
#define CSW_LAST_AGE   2400

#define CSW_PAD        0x3b0
#define CSW_BODY       0x400
#define CSW_OPEN       (CSW_BODY - 40)
#define CSW_CODE_BYTES 0x800
#define CSW_I_LINES    ((CSW_CODE_BYTES - (CSW_OPEN & -32)) / 32)

#define CSW_PRE        0
#define CSW_POST       (CSW_PRE + CSW_LINES * 4)
#define CSW_IPRE       (CSW_POST + CSW_LINES * 4)
#define CSW_IPOST      (CSW_IPRE + CSW_I_LINES * 4)
#define CSW_STAMP      (CSW_IPOST + CSW_I_LINES * 4)
#define CSW_ORDERED    (CSW_STAMP + 24)
#define CSW_EDGE       (CSW_ORDERED + 4)
#define CSW_BEAM       (CSW_EDGE + 8)
#define CSW_RI         (CSW_BEAM + 8)
#define CSW_PRIME_SEEN (CSW_RI + 8)
#define CSW_VI_CONTROL (CSW_PRIME_SEEN + 4)
#define CSW_COLD       (CSW_VI_CONTROL + 4)
#define CSW_SAVED_TAG  (CSW_COLD + 4)
#define CSW_SAVED_REGS ((CSW_SAVED_TAG + 15) & -8)
#define CSW_LIVE_BYTES (CSW_SAVED_REGS + 64)

#define CSP_DONOR        0x8025c200
#define CSP_OTHER        (CSW_DEMAND + 0x1000 + CSW_PRIME)
#define CSP_DONOR_PRIME  (CSP_DONOR + CSW_PRIME)
#define CSP_WRITE_WORD   0xe57b312d
#define CSP_DIRTY_WORD   0x47d38129
#define CSP_DONOR_WORD   0x6139bd74
#define CSP_OTHER_WORD   0xa0b4ed63
#define CSP_AGE          384
#define CSP_LAST_AGE     640

#define CSP_RESIDENT     CSW_LIVE_BYTES
#define CSP_INCOMING     (CSP_RESIDENT + 4)
#define CSP_WRITE        (CSP_INCOMING + 4)
#define CSP_DIRTY        (CSP_WRITE + 4)
#define CSP_REMOTE_SEEN  (CSP_DIRTY + 4)
#define CSP_DRAIN        (CSP_REMOTE_SEEN + 4)
#define CSP_COMPLETE     (CSP_DRAIN + 4)

#endif
