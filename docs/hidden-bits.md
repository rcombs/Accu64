# Reading RDRAM hidden bits

[Snapper64](https://github.com/HailToDodongo/snapper64/tree/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests)
demonstrates the independent CPU and RDP paths. Both rows use MI_MODE
EBUS for exactly one uncached load per call, following the RDK MI mode
definitions. The copied assembly warms itself, masks are prepared in
registers and interrupts stay off. No instruction miss or stack access
may occur between enabling and clearing EBUS. The four low result bits
correspond to bytes zero through three in descending bit order.

* **2905** writes two halfwords, then replaces the low byte of each.
  [WCK1](sp-ibist.md) fields 32–35 show the initial duplicated bits,
  all sixteen final nibbles, the ordinary data word and mode cleanup.
  A halfword's two hidden bits can differ even with the same visible data.
* **2906** draws one white RGBA16 pixel into either half of a cleared
  word. The [sample positions](rdp-alpha-coverage.md) give one through
  eight samples. With AA and WRAP enabled and image reads disabled, the stored coverage equals the sample count minus one.
  Fields 32–34 check the visible pair including coverage bit 2, EBUS
  bits 1–0 and mode cleanup. The other pixel must stay clear.

Only CPU byte and halfword production and RDP color output are covered.
This comparison is independent of VI filtering and of how the blender
later interprets stored coverage.
