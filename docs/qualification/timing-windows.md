# Timing windows under controlled hardware states

The [audit](../timing-window-audit.md) describes the earlier checks.
All intervals below are CP0 Count ticks. The ROM scores each visit.
The ranges in the measurements summarize raw packets and do not
replace individual checks.

## Setup and replay

Use an NTSC original console with Expansion Pak and the standard
catalog. Send `CONFIG CPU_TRAVERSAL 1` before requesting #1018.
Use `RUN id` with the optional eight-digit hexadecimal parameter.
Preserve the result and the accompanying capture for each command.
These were targeted USB runs on direct boot. The merge queue handles
the complete cold Default and warm suite on the rebased ROM.

## Why the checks changed

* **#2433**. The polled +68 cut sometimes issues the LW at +72
  and sometimes at +74 from the release lower stamp. Two counted
  paths land on those openings without waiting for a favorable poll.
  Each keeps the original LW site and pairs the same opening with
  the parked address. Both are required in Default. Parameter
  `0000000A` runs every placement and both directions in both orders.
  Default and `00000001` also check the +32 local memory probes.
  The opening is +36…38 relative to the offer bracket. The same
  pass must have intersecting RI-relative quiet and live offers.
  One reverse same-bank +74 pair took 43 live and 21 parked,
  versus 42 and 22 in the control. Both openings were +71…74.
  The early grade covers +4…10 incoming and +5…12 outgoing,
  including one tick per read. The later grade shifts by 12.
  Default prepares quiet VI once and keeps it stopped across the
  SP cohorts. Parameters 7, 8, 9 and B exercise the separate controls.
* **#858**. After warming, the stopped arms start from one BANK
  rise at either +160 or +800. A different refresh alignment shifted
  the uncached loop by about 39 without changing the copy length.
  Visible loops start just after the 190 to 192 transition.
  The size and scanout contrasts check for common shifts across aliases.
  The visible uncached size difference reached +77 in a provisional
  run. Compared with the matched +71 control the 309-doubleword loop
  took five ticks more, followed by four fewer ticks in the final
  read. Another +800 visit with VI stopped measured +67.
  Both members of each pair start from independently sampled edges.
  Subtracting the two edge-to-completion brackets retains that
  uncertainty. The actual loop costs still receive separate alias
  grades by length and opening.
* **#1018**. The traversal gate warms separately from the parser
  body. Invalidating the body retains the cold entry cost. A sampled
  rise and actual entry stamp distinguish the two programmed delays
  and identify missing openings separately from timing misses.
* **#1024 and #1026**. Measure from the actual RD64B write using
  verified READ responders. Exercise masks 0, 1, 3, 7 and F with
  neutral replay inputs. This covers every count. The earlier
  [all-layout READ control](../si.md#controller-detection-and-pif-replies)
  provides independent evidence about layout at fixed count.
  The first SP completion in #1024 can be later than subsequent
  completions. The switch to SP-only polling also moves with SI
  service. The AI-specific
  SP bands cover both visit orders and all five counts.
* **#1235**. Match the even starting field in all three arms.
  This puts the same parity on each side of the signed contrast.
  Allow two fields for alignment before the active slot, plus the
  complete initial AI drain. Count rolls naturally. The first
  sample of the slot wait is eligible even at its trailing edge.
* **#1402**. The first service read may see different amounts of
  playback. Instead of selecting on that outcome, bracket the fifth
  LEN decrement, which follows the second offer and precedes the
  earliest retrace of interest. The remaining bytes predict promotion
  in either descriptor order. Retain the original admission check.
* **#1541 and #1543**. The first BANK change seen on entering
  halfline 184 could belong to 184 or 186. The two release ages
  differed by one horizontal period. Enter 184 from 182, wait half
  a line, then take the very next change in either direction.
  All RI polling ends before END and SP release. The signed intervals
  include the polling cost of each of the eight-load foreground blocks.
* **#1510**. Parameter `00000005` compares both endpoints within
  the same beam, depth and H_START state in units of the polling step.
  Parameters `00000013` and `00000014` require a common opening
  across observers. Subtract the matched remote bracket directly
  from the same-page bracket. All three reads must admit the same
  sham completion within its measured aperture. If a read completes
  in [a,b] and its calibrated excess is [x,y], it allows a sham
  completion in [a−y,b−x]. The intersection retains the shared
  uncertainty once per visit, beam, H_START, cadence and endpoint.

  In a provisional open H_START test at halfline 194, raw DP
  completed on poll 1,074 for the on-page read, one earlier than
  the control. The +2 MiB read still took 1,062 polls. Their
  difference could end at +4,985, short of the provisional +5,100.
  The actual opening brackets intersected and the first read cost
  20 versus 23 Count. An endpoint table based on observed clusters
  did not account for independent polling phases. At period 384,
  the common-sham rule implies +3,400…8,080 for this pair, compared
  with the former +1…12,000. It also rejects individually admissible
  comparisons that require incompatible times for the same sham.

## Scoped hardware results

ROM SHA-256 `2042a2a6b20402e4f7a5bc612fbe55aa7d98eabac5dc08fd78527a643c8fb69b`.
The ROM displayed `e4de69e` with the final CPU and grant changes
in the working tree. The committed sources through `6b1d7a39` match
those changes. The pinned libdragon revision was `e356bf3f56f7`.

Two independent direct boots ran 33 individual commands each with
different orders. Both completed with zero failures or skips. Each
included #858 four times, #1018 twice, #1024 and #1026 once per
responder count, #1235, #1402, #1541, #1543, all three #1510
parameters, #2433 Default twice, A three times, and 1, 7, 8, 9 and
B once each. An intervening host command-list error ended another
boot after two passing #858 and two passing #2433 A commands.
All four captures were retained separately. Every result and
capture CRC was checked. The following measurements use the two
complete boots only.

| Check | Observed Count |
| --- | --- |
| #858 alias, 301 doublewords at +160, +800, visible | 1,776–1,777 / 1,815–1,818 / 2,344–2,347 |
| #858 alias, 309 doublewords in the same order | 1,824–1,825 / 1,862–1,867 / 2,393–2,398 |
| #1018 weighted conflict, alternating and grouped | 89,207–89,222 / 77,309–77,346 |
| #1024/#1026 combined issue-to-SI brackets by increasing population | 46,939–47,076 / 49,202–49,321 / 51,430–51,599 / 53,693–53,845 / 55,954–56,102 |
| #1402 first promotion minus remaining playback prediction | −38…+59 |
| #1541/#1543 release from sampled BANK transition | 10,061–10,096 |
| #2433 fixed +72, incoming and outgoing | +5…7 / +7…10 |
| #2433 fixed +74, incoming and outgoing | +18…20 / +19…21 |
| #2433 local read, quiet and active | 16–17 / 47–49 |

In both #1235 captures only the active arm crossed zero. All three
#1510 scopes passed in both orders. Compact #2433 took 159.46–160.13 ms
between USB test markers and 178.4–198.1 ms from command to test end.
The 185 host tests passed, including legacy and extended packet layouts.
These runs cover neutral replay inputs on NTSC. They do not establish
timing for physical controllers, every port layout or other regions.
