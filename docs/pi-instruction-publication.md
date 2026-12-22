# PI DMA behind a warm instruction cache

Default row 2004 checks instruction publication after cartridge-to-RDRAM PI
DMA. The experiment follows the distinction made by
[Mr-Wiseguy's cache tests at 149b01d4](https://github.com/Mr-Wiseguy/N64-Cache-Emulation-Tests/blob/149b01d4ad41df44700c8b3b3c0eb0f13f77c433/src/main/cachetests.cpp):
DMA changes RAM while an instruction-cache line can retain old instructions.
Accu64 independently constructs the fixture and adds negative invalidation
controls, two target placements, two old/preset values, and DMA witnesses.

The [VR4300 manual, CACHE pp. 402–405](https://hack64.net/docs/VR43XX.pdf)
distinguishes hit invalidation, which compares a physical tag, from index
invalidation. Its 16 KiB instruction cache makes a +0x4000 address select
the same index with a different tag. Appendix D has no applicable restriction.
[Programming Manual chapter 8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-01.html)
and [osPiRawStartDma](https://ultra64.ca/files/documentation/online-manuals/functions_reference_manual_2.0i/os/osPiRawStartDma.html)
describe PI transfer ownership and alignment.

Each arm installs an ORI followed by NOPs in a 32-byte target line. The
following line holds its return. Executing the target first must produce
the old marker. PI then copies 32 zero bytes over the instruction line:
the ROM's existing DragonFS padding supplies these NOP instructions.
No new asset, cartridge write or separate ROM is required.

The uncached RAM witness must read zero, while another cached execution
must still produce the old marker. The selected cache operation then
determines what the final execution sees:

| Operation after DMA | Final execution |
| --- | --- |
| None | Old marker |
| Hit Invalidate at the target | Preset value survives the new NOPs |
| Index Invalidate at target +0x4000 | Preset value |
| Hit Invalidate at target +0x4000 | Old marker |
| Hit Invalidate at the neighboring line | Old marker |

All five operations run at both target locations with both marker/preset
pairs, for 20 arms. Every arm checks all three execution results, RAM,
completion, both PI cursors, raw interrupt and acknowledgement. Runtime
payload/guard checks require exactly the selected 32 bytes to change; the
remaining image, return instructions and surrounding guards must survive.
Missing arms, timeout or failed setup prevent a passing result.

The entire assembly image lives in named scratch at 0x801a4000. It enters
uncached, fills all image lines after entry, then executes cached through
the target calls, DMA launch, bounded poll, invalidation, observations and
return. It has no external helper calls or stack traffic. Interrupt delivery
is saved and disabled before preparation, then restored after PI cleanup;
otherwise the SDK can acknowledge completion and evict the warmed code.
PI register restoration and Status readback contribute to the verdict.
Count bounds the poll at 30 ms and records diagnostic duration. There is
no instruction-latency or DMA-throughput verdict.

All live state and the verdict stay in named packet scratch. The console
result row scores every comparison. USB RAW 2004 and the optical raw viewer
export PIP1: a 32-byte header, 64-byte semantic verdict, 16-byte saved-state
record and twenty 72-byte observations. Decode with
python3 tools/check_pi_instruction_publication.py raw.bin --check.

The suite's skip and replay lists use main's stack storage alongside the
result rows. Their allocation grows in whole 8 KiB units; this removes two
growing arrays from the resident fixture window. The PI branch's scoped
qualification also exercises schedule capacity, explicit skip/reset,
reordered dispatch and the original boot probes.
