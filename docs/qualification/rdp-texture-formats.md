# Numeric RDP texture format qualification

Base `1c52da0ca16e65e6fe69dc9aeede6b39b7e921d0`, fixture commits
`2120a192` and `fdaeb31d`, implementation `1fb64678`.
Qualified unselected ROM SHA-256:
`b49efd62993f3344fa37459d4bfe8007e50dc050b6dfe8674658cf0487af672d`.
It displays the second fixture revision; frozen source identifies the consumer.
Subsequent changes affect documentation and displayed revision only.

Four independent boots used original NTSC N64/Expansion Pak, SummerCart64
direct boot, isolated EEPROM and the standard authenticated neutral receiver:
JF:V 1 / JY:V 1 with waits 900 on all four ports. Every lease completed
power-off and controller restoration, including both retained failing setups.

The corrected cold scope and four regular-ROM executions passed every one
of row 2600's 54 arms and 19,392 checks. The corrected regular sequence was
2600,1100,2600,1136,2004,2600; every visit passed, including 1100's timing
bounds. New-row dispatch was 64.705, 59.036 and 54.651 ms; an earlier valid
visit measured 64.568 ms. Regular guest execution was 35.927–35.929 ms.
Full dispatch includes overlay loading, initialization, execution, scoring
and cleanup, excluding raw export. The safe row runs in Default.

Fourteen combinations cover RGBA16/32, I4/8, IA4/8/16, CI4/8 with both
RGBA16 and IA16 TLUTs, CI4 banks 0/5, and exact YUV conversion. Two patterns
and separate RGB/alpha-to-RGB draws check component boundaries, nibble/row
ordering, palette addressing, full native alpha precision and split TMEM
banks. YUV checks RGB and complete chroma pairs without a native-alpha claim.
All pixels, outside guards, input/palette buffers, completion/cursors,
interrupt acknowledgement and restoration contribute to the ROM verdict.

V1's 54-arm run retained 372 pixel failures, while native RGBA/I/IA and every
setup/guard/restoration check passed. Indexed results exposed incorrect
16-bit TLUT tile addressing; the established loader uses 4-bit addressing
with a 16-bit source to replicate each entry into four banks. YUV results
exactly decoded the source with its bytes reversed within each 16-bit word.
The corrected source packs U:Y0 and V:Y1. V2 fixes these two input/setup
errors; independent expected pixel colors remain unchanged. The 30 ms
completion budget is unchanged. V1 ROM/ELF, source, full failing packet and
transcript are retained.

The first v2 reorder attempt passed the new row and cold-only TLUT control
1119. That control intentionally leaves DPC status 0xf0 and requires a cold
restart. The next new-row call correctly rejected the busy fixture, with
zero measured arms and a failed ownership check. This is retained as a
failing, unsupported test sequence. The corrected independent boot uses
supported Default controls and passes without a ROM change. No valid failing
pixel observation was discarded or accepted by retry.

Host suite: 218 tests, ten optional skips. Reference anchors check bit
replication, native bytes, palette banks/alpha, exact YUV conversion and its
fixed-point rounding margins. All five commit boundaries build; generated
index and fixture checks pass. Data commits precede their consumer. No new
resident test state or binary code-shape validator was added.

Durable archive `rdp-texture-formats-b49efd62993f` retains both fixture
versions, all four boots and partial/complete receipts, raw and decoded
observations, source/bundle, runners, host/build logs, EEPROM seed and pinned
upstream examples/license with reread checksums. RTF1's complete 111,152-byte
packets retain all command lists and observations; the existing optical raw
viewer exports the same data. No new optical capture comparison was made.
Rebased full cold Default/warm ALL qualification remain the merge worker's
gate, including every other subsystem.

[Construction, references and scope](../rdp-texture-formats.md)
