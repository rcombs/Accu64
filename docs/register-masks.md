# Diagnostic address and watch register masks

[Snapper64's register checks](https://github.com/HailToDodongo/snapper64/blob/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests/RegMasking.cpp)
motivate checking register readback independently of its effects. Use the [WCK1 decoder](sp-ibist.md) for per-pattern readbacks.

* **2917** checks the VR4300 WatchLo and WatchHi fields with zeros,
  ones, alternating patterns and every individual bit. MTC0 and MFC0
  exercise masks FFFFFFFB and 0000000F. The assembly saves and restores
  both registers without data references while the pattern is armed.
  Fields 32–35 are the two reads and both restoration checks.
  See the [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf),
  WatchLo and WatchHi registers, and [the watchpoint tests](cpu.md#watchlo-physical-address-exceptions).
* **2918** checks [VI_TEST_ADDR](https://n64brew.dev/wiki/Video_Interface?oldid=5791#0x0440_0038_-_VI_TEST_ADDR)
  after quieting scanout. The test supplies sync timing for the empty
  field even on a cold boot before display initialization. Arm FFFF,
  field 0 checks setup. It combines each legal slot with all high
  bits set and also walks each input bit independently. Field 32
  checks zero, 33 the low seven bits, and 34 the restored address.
  The test leaves the staged data alone. [2720](vi-replicate.md)
  separately checks the line-buffer write path.
