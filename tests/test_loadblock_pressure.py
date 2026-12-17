import unittest

from tools.check_loadblock_pressure import CPU_SPACING, summarize


class LoadBlockSpacingTests(unittest.TestCase):
    def test_interaction_uses_each_cpu_profile(self):
        rows = []
        # The live upload exceeds the masked list by CPU-alone and SP-alone
        # costs plus a distinct joint effect for each refill pattern.
        interactions = (0, 4000, 1400, 660, 1500)
        for cpu, profile in enumerate(CPU_SPACING):
            for sp in ("local", "read"):
                for upload in (0, 1):
                    ticks = 15
                    if upload:
                        ticks += 3700 + 50 * cpu
                        if sp == "read":
                            ticks += 800 + interactions[cpu]
                    rows.append(dict(
                        visit=0, bytes=2048, observer="quiet", clean=cpu, dma=sp,
                        upload=upload, flags=0, end_open_count=(578, 608),
                        release_open_count=(642, 672), cpu_profile=profile,
                        settled_tmem=ticks, cpu_loads=64, cpu_refills=16 * cpu,
                        cpu_period=224 if cpu >= 2 else 0, sp_reads=40 if sp == "read" else 0,
                        sp_overrun=int(profile == "half-clustered" and sp == "read" and upload),
                    ))
        decoded = summarize(dict(magic="LCP3", rows=rows))["spacing"]
        for profile, expected in zip(CPU_SPACING[1:], interactions[1:], strict=True):
            self.assertEqual(decoded[f"0/2048/quiet/read/{profile}"]["tmem"], expected)
        clustered = decoded["0/2048/quiet/read/half-clustered"]
        self.assertEqual(clustered["cluster_minus_even_tmem"], 100)
        self.assertFalse(clustered["cluster_minus_even_no_sp_overrun"])
