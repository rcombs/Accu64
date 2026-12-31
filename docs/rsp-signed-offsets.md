# Signed offsets in RSP vector memory instructions

Default rows **2132** (`rsp.memory.load-signed-offsets`) and **2133**
(`rsp.memory.store-signed-offsets`) check the signed seven-bit displacement
in every vector load/store encoding from BV through TV. Each row runs 60
visits: twelve operations crossed with offsets **−64, −1, 0, +1 and +63**.
This complements the full alignment/element matrices in 2100–2111 and
2120–2131, whose tested instruction uses offset zero.

The [SGI RSP Programmer's Guide v1.1, chapter 3, pp. 48–55](https://bukosek.si/hardware/collection/sgi-o2/n64-rsp-programmers-guide.pdf#page=48)
describes the address fields, ignored upper base bits, item-size scaling
and load/store pipeline. The
[RSP Vector Instructions reference, Loads and stores](https://emudev.org/2020/03/28/RSP#loads-and-stores)
describes the signed displacement and hardware byte routing. The existing
qualified routing models supply the expected bytes; this fixture changes
the encoded displacement rather than folding it into the base register.

| Operation suffix | Displacement scale |
| --- | ---: |
| BV | 1 byte |
| SV | 2 bytes |
| LV | 4 bytes |
| DV, PV, UV | 8 bytes |
| QV, RV, HV, FV, WV, TV | 16 bytes |

The expected address is `(base + signed_offset * scale) & 0xfff`.
An emulator that treats the field as unsigned reaches an address
`128 * scale` bytes away for either negative offset. The minimum negative
offset starts at base 7 and underflows DMEM; the +1 control starts at
`DEAD0FFF` and wraps forward. The −1 control also uses that high-bit base;
the other controls use base 7. These cases select vector 7/element 0 or
vector 31/element 2, including a transpose register-bank edge.

The fixture fills DMEM with `(byte_address ^ (byte_address >> 8)) + 0x39`,
truncated to a byte. This distinguishes every sign-error distance,
including the 2 KiB separation of the quad/transpose forms. All 32 vectors
have distinct initial bytes, staged at DMEM `0x800`. Each complete guest
loads them, executes the selected memory instruction, waits three independent
instructions, and spills the vector file at `0x400`. No correct store touches
that readback area. The shared runner copies the complete generated guest
to IMEM, bounds completion and checks terminal PC, HALT/BROKE and MI.SP.

The CPU compares **all 1,024 words of DMEM** against the expected image on
every visit, including every vector's readback, the input staging area,
the intended footprint, and all untouched guards. It checks completion and
the total visit count separately. Cleanup restores the borrowed SP/video,
scalar, vector, accumulator and flag state, with scored readback. Every
failure reaches the ROM result; the host decoder adds no required verdict.
No timing band or statistical acceptance is used.

LWV is a no-op on the qualified hardware, so its two negative-offset visits
check preservation rather than an observable address. The unsigned-offset
counterexample must fail **22 of 24 negative load visits** and **all 24
negative store visits**; all 36 nonnegative controls in each row must still
pass. These are selected address/element witnesses, not an exhaustive sweep
of every base register, displacement or routing combination.

## Capture and scorer checks

Run either row and retrieve `RAW 2132` or `RAW 2133`. Optical Raw capture
exports the same retained bytes; USB carries them as framed text. The
matching checker accepts a raw packet, a cold ASMB mailbox or a terminal log:

```sh
python3 tools/check_rsp_offsets.py session.txt --id 2132 --check --summary
python3 tools/check_rsp_offsets.py stores.bin --check > stores.json
```

RVO1 version 1 contains eight big-endian header words: magic, version, test
ID, store flag, recorded count, sample stride, expected arms and words per
image. The 64-byte semantic log follows. Each 4,136-byte sample holds ten
words (instruction, full base, signed address, unsigned address, completion,
mismatching-word count, first bad word, actual, expected, reserved zero),
then the full 1,024-word DMEM image. A complete packet is 248,256 bytes,
within the existing shared capture capacity. A stopped guest retains its
recorded sample prefix and a failing completion/count verdict.

The native test compiles the actual ROM guest builder and grader. Its
execution adapter decodes the instruction's seven-bit field independently;
the counterexample changes only signed versus unsigned address generation,
retaining valid completion, byte routing and readback. It also checks that
a stopped guest cannot pass. The adapter can replay original-console
images, first requiring that its correct execution reproduces every captured
word, then feeding a coherent unsigned-address counterpart through the same
ROM checks. See `tests/rsp_offset_native.c` and `tests/test_rsp_offsets.py`.

[Original-console qualification and counterexample evidence](qualification/rsp-signed-offsets.md)
