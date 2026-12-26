"""Check the actual C encoder against the independent Python packet reader."""

from pathlib import Path
import os
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import check_text, decode, decode_video


ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "report.h"
#include <stdio.h>
#include <string.h>

static int print_eeprom_pages(void)
{
    static const struct accu_test test = {.id = 585};
    const struct accu_row row = {&test, {ACCU_DIFFERENT, 1, 0, 0}};
    uint32_t words[] = {
        0, 585, 256, 0, 0, 14, 3, 2, (uint32_t)-5, 200,
        0x01000000, 0x0300c080, 0x0300c080, 0x0300c000,
        10, 12, 500, 510, 505, 515, 690, 700,
    };
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    accu_packet(packet, &row, 1, 0, 3, 9);
    if (fwrite(packet, sizeof packet, 1, stdout) != 1)
        return 1;
    memset(packet, 0, sizeof packet);
    accu_eeprom_packet(packet, words, sizeof words / sizeof *words, 1, 3, 9);
    if (fwrite(packet, sizeof packet, 1, stdout) != 1)
        return 1;
    words[3] = 1;
    words[5] = 11;
    words[6] = 1;
    words[7] = words[8] = words[12] = words[18] = words[19] = 0;
    words[11] = words[13];
    accu_eeprom_packet(packet, words, sizeof words / sizeof *words, 2, 3, 9);
    return fwrite(packet, sizeof packet, 1, stdout) != 1;
}

static int print_cartridge_pages(bool readable)
{
    static const struct accu_test test = {.id = 588};
    const struct accu_row row = {&test, {ACCU_OBSERVED, 64, 0, 0}};
    uint8_t header[ACCU_CART_HEADER_BYTES] = {
        [0] = 0x80,
        [0x10] = 0x12, [0x11] = 0x34, [0x12] = 0xab, [0x13] = 0xcd,
        [0x17] = 0x04,
        [ACCU_CART_REVISION_OFFSET] = 2,
    };
    memcpy(header + ACCU_CART_TITLE_OFFSET, "EXAMPLE ROM    ", 15);
    memcpy(header + ACCU_CART_CODE_OFFSET, "NXXE", ACCU_CART_CODE_BYTES);
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    accu_packet(packet, &row, 1, 0, 2, 11);
    if (fwrite(packet, sizeof packet, 1, stdout) != 1)
        return 1;
    memset(packet, 0, sizeof packet);
    accu_cart_packet(packet, readable ? header : NULL, 1, 2, 11);
    return fwrite(packet, sizeof packet, 1, stdout) != 1;
}

static int print_skip_summary(void)
{
    static const struct accu_test observation = {.observation = true};
    static const struct accu_test comparison = {0};
    static const struct accu_test on_demand = {.observation = true, .on_demand = true};
    static const struct accu_test expansion = {.observation = true, .expansion = true};
    static const struct accu_row rows[] = {
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_COLD_RESTART, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_FAST_MODE, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_TARGETED, 0, 0}},
        {&on_demand, {ACCU_SKIPPED, ACCU_SKIP_ON_DEMAND, 0, 0}},
        {&expansion, {ACCU_SKIPPED, ACCU_SKIP_EXPANSION, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_CONTROLLER_FIXTURE | 3u, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_UNSUPPORTED_CONTROLLER | 4u, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_BATCH_CONFIG, 0, 0}},
        {&observation, {ACCU_SKIPPED, ACCU_SKIP_RUNTIME_CONFIG, 0, 0}},
        {&observation, {ACCU_SKIPPED, 1, 0, 0}},
        {&observation, {ACCU_DIFFERENT, 4, 0, 0}},
        {&observation, {ACCU_OBSERVED, 0, 0, 0}},
        {&comparison, {ACCU_OBSERVED, 1, 0, 0}},
        {&observation, {ACCU_PENDING, 0, 0, 0}},
        {&observation, {ACCU_EQUAL, 0, 0, 0}},
    };
    struct accu_summary summary = accu_summarize(rows, sizeof rows / sizeof *rows);
    printf("%hu %hu %hu %hu %hu %hu %hu\n", summary.counts[SUMMARY_SKIPPED],
           summary.skips[ACCU_SKIP_EXPECTED], summary.skips[ACCU_SKIP_CONFIGURED],
           summary.skips[ACCU_SKIP_UNEXPECTED], summary.missing_observations,
           summary.passed, summary.failed);
    return 0;
}

static int print_trace(unsigned bytes)
{
    static uint8_t data[861064];
    uint8_t packet[ACCU_PACKET_MAX];
    for (unsigned i = 0; i < bytes; ++i)
        data[i] = i;
    const uint32_t crc = accu_report_crc32(data, bytes);
    for (unsigned page = 0; page < (bytes + ACCU_TRACE_CHUNK - 1) / ACCU_TRACE_CHUNK; ++page) {
        accu_trace_packet(packet, 1505, data, bytes, page, crc);
        if (fwrite(packet, sizeof packet, 1, stdout) != 1)
            return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == 't')
        return print_trace(256);
    if (argc > 1 && argv[1][0] == 'l')
        return print_trace(861064);
    if (argc > 1 && !strcmp(argv[1], "eeprom"))
        return print_eeprom_pages();
    if (argc > 1 && !strcmp(argv[1], "cart"))
        return print_cartridge_pages(true);
    if (argc > 1 && !strcmp(argv[1], "unknown"))
        return print_cartridge_pages(false);
    if (argc > 1 && argv[1][0] != 'i')
        return print_skip_summary();
    static const struct accu_test tests[] = {
        {.id = 3, .name = "exact"}, {.id = 8, .name = "timed"}, {.id = 10, .name = "fault"},
        {.id = 1517, .name = "interval", .observation = true},
    };
    struct accu_row rows[] = {{.test=&tests[0]}, {.test=&tests[1]}, {.test=&tests[2]}, {.test=&tests[3]}};
    accu_exact(&rows[0].result, 42, 42);
    accu_timing(&rows[1].result, -20, -10, 5);
    rows[2].result = (struct accu_result){ACCU_FAULT, 0x80000024, 0x80001000, 0xA0000001};
    accu_observe_interval(&rows[3].result, 163020, 163097);
    if (accu_offset(&rows[1].result) != -17 || accu_outside(&rows[1].result) != -10)
        return 1;
    uint8_t packet[ACCU_PACKET_MAX] = {0};
    if (argc > 1) {
        const struct accu_export_identity identity = {
            .build = "Git 123abcd", .rom_crc1 = 0x10203040, .rom_crc2 = 0xaabbccdd,
            .ram_bytes = 0x800000, .cpu_prid = 0xb22, .cpu_fcr0 = 0xa00,
            .cart = {0x53437632, UINT32_MAX, UINT32_MAX, 0x20014, 2},
            .usb_cart = 3, .tv_type = 1, .reset_type = 0, .controller_mask = 5,
            .controller_styles = {1, 0, 2, 0},
        };
        struct accu_summary summary = accu_summarize(rows, 4);
        accu_summary_identified(packet, &summary, 7, &identity);
        if (fwrite(packet, sizeof packet, 1, stdout) != 1)
            return 1;
        uint8_t data[256];
        for (unsigned i = 0; i < sizeof data; ++i)
            data[i] = i;
        accu_trace_identity_packet(packet, 1505, sizeof data, accu_report_crc32(data, sizeof data),
                                   &identity);
        return fwrite(packet, sizeof packet, 1, stdout) != 1;
    }
    accu_packet(packet, rows, 2, 0, 2, 7);
    if (fwrite(packet, ACCU_PACKET_MAX, 1, stdout) != 1)
        return 2;
    accu_packet(packet, rows+2, 2, 1, 2, 7);
    if (fwrite(packet, ACCU_PACKET_MAX, 1, stdout) != 1)
        return 3;
    uint8_t summary_packet[ACCU_PACKET_MAX] = {0};
    struct accu_summary summary = accu_summarize(rows, 4);
    if (summary.passed != 2 || summary.failed != 2)
        return 4;
    accu_summary_packet(summary_packet, &summary, 7, "Git 1234abcdef");
    return fwrite(summary_packet, ACCU_PACKET_MAX, 1, stdout) != 1;
}
'''


class OpticalFrame:
    width, height = 320, 240

    def __init__(self, packet):
        self.packet = packet

    def convert(self, mode):
        return self

    def getpixel(self, xy):
        x, y = xy
        bit = (y - 178) // 3 * decode.COLUMNS + (x - 10) // 3
        return 255 if self.packet[bit // 8] & (0x80 >> (bit % 8)) else 0


def summary_packet(*, version=1, total=45):
    header = struct.pack(">4sBIH9H", b"AS64", version, 0x01020304, total, *range(1, 10))
    return (header + struct.pack(">I", zlib.crc32(header))).ljust(200, b"\0")


def observation_packet(test_id, value, lower, upper):
    words = (word & 0xffffffff for word in (value, lower, upper))
    payload = decode.HEADER.pack(b"AC64", 1, 1, 0, 1, 7) + decode.RECORD.pack(test_id, 4, *words)
    return (payload + struct.pack(">I", zlib.crc32(payload))).ljust(decode.PAGE_BYTES, b"\0")


class ReportTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with TemporaryDirectory() as work:
            path = Path(work)
            (path / "main.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "src", ROOT / "src/report.c", path / "main.c",
                            "-o", path / "report"], check=True)
            data = subprocess.check_output([path / "report"])
            cls.data = data[:2 * decode.PAGE_BYTES]
            cls.encoded_summary = data[2 * decode.PAGE_BYTES:]
            cls.skip_summary = subprocess.check_output([path / "report", "skips"], text=True)
            cls.trace = subprocess.check_output([path / "report", "trace"])
            cls.large_trace = subprocess.check_output([path / "report", "large"])
            cls.identified = subprocess.check_output([path / "report", "identity"])
            cls.eeprom_pages = subprocess.check_output([path / "report", "eeprom"])
            cls.cartridge_pages = subprocess.check_output([path / "report", "cart"])
            cls.unknown_pages = subprocess.check_output([path / "report", "unknown"])

    def test_cartridge_header_round_trip(self):
        header = decode.RAM_HEADER.pack(b"AC64", 1, 11, 2)
        first, cart = decode.decode_block(header + self.cartridge_pages)
        self.assertEqual(first["results"][0]["value"], 64)
        self.assertEqual(cart["cartridge"], {
            "title": "EXAMPLE ROM", "product_code": "NXXE", "region_code": "E",
            "revision": 2, "crc1": "1234abcd", "crc2": "00000004",
        })
        self.assertEqual(decode.optical_page(OpticalFrame(self.cartridge_pages[decode.PAGE_BYTES:]),
                                             10, 178, 3, 3), cart)
        self.assertIsNone(decode.decode_block(header + self.unknown_pages)[1]["cartridge"])
        bad = bytearray(self.cartridge_pages)
        bad[decode.PAGE_BYTES + 22] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.decode_block(header + bad)

    def test_c_trace_round_trip(self):
        expected = bytes(range(256))
        first, last = (decode.decode(self.trace[i:i + decode.PAGE_BYTES])
                       for i in range(0, len(self.trace), decode.PAGE_BYTES))
        for index, chunk in enumerate((first, last)):
            self.assertEqual(chunk["type"], "trace")
            self.assertEqual(chunk["id"], 1505)
            self.assertEqual(chunk["bytes"], len(expected))
            self.assertEqual(chunk["crc32"], zlib.crc32(expected))
            self.assertEqual(chunk["page"], index)
            self.assertEqual(chunk["pages"], 2)
        self.assertEqual(bytes.fromhex(first["payload"] + last["payload"]), expected)

    def test_large_capture_round_trip(self):
        collector = decode_video.Collector()
        payload = bytearray()
        for offset in range(0, len(self.large_trace), decode.PAGE_BYTES):
            chunk = decode.decode(self.large_trace[offset:offset + decode.PAGE_BYTES])
            collector.add(chunk, 0)
            payload.extend(bytes.fromhex(chunk["payload"]))
        self.assertEqual(payload, (bytes(range(256)) * 3364)[:861064])
        trace, = collector.trace_report(None)
        self.assertTrue(trace["complete"])
        self.assertEqual(trace["bytes"], 861064)
        damaged = bytearray(self.large_trace[:decode.PAGE_BYTES])
        damaged[30] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.decode(damaged)

    def test_eeprom_trace_round_trip(self):
        pages = decode.decode_export(self.eeprom_pages)
        # A failed paced result still carries readiness traces.
        self.assertEqual(pages[0]["results"][0]["kind"], "different")
        busy, first_only = (page["trace"] for page in pages[1:])
        self.assertEqual((busy["capacity_blocks"], busy["trial"], busy["gap_count"]), (256, 0, 0))
        self.assertEqual((busy["lower_count"], busy["upper_count"]), (-5, 200))
        self.assertEqual(busy["anchors"]["write_rd_irq"], [500, 510])
        self.assertEqual(busy["last_busy"], {"flags": 3, "reply": "00c080"})
        self.assertFalse(first_only["busy_observed"])
        self.assertIsNone(first_only["lower_count"])
        self.assertEqual(first_only["upper_count"], 200)
        trace = bytearray(self.eeprom_pages[decode.PAGE_BYTES:2 * decode.PAGE_BYTES])
        trace[35] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.decode(trace)

    def test_eeprom_restoration_packet_distinguishes_mismatch_and_missing_readback(self):
        # Block 0x2f differs, block 0x30 matches, and block 0x31 has no valid
        # final readback. The contents of an unread receive buffer are ignored.
        words = [3, 585, 256, 0x2f, 1, 0x403, 0x82, 0x020301]
        words.extend([0, 11, 0, 22, 0, 0, 0, 0, 0, 0, 0, 44])
        words.extend([0, 5, 0, 5, 0, 0] + [0] * 12)
        packet = decode.HEADER.pack(b"EE64", 1, len(words), 1, 2, 9)
        packet += struct.pack(f">{len(words)}I", *words)
        packet += struct.pack(">I", zlib.crc32(packet))
        trace = decode.decode(packet)["trace"]
        guard, match, unread = trace["blocks"][:3]
        self.assertTrue(trace["si_idle"])
        self.assertEqual(trace["attempt"], 1)
        self.assertTrue(guard["guard"])
        self.assertFalse(guard["matches_original"])
        self.assertTrue(match["matches_original"])
        self.assertEqual(match["restore_step"], "rewritten")
        self.assertEqual(match["paced_readback"], "000000000000002c")
        self.assertEqual(unread["restore_step"], "rewrite_readback_mismatch")
        self.assertTrue(unread["dirty_after"])
        self.assertIsNone(unread["after_restore"])
        self.assertIsNone(unread["matches_original"])

        readiness = struct.unpack_from(">22I", self.eeprom_pages, decode.PAGE_BYTES + decode.HEADER.size)
        inline = (*readiness, 0x12f, *words[5:20])
        packed_trace = decode.decode_eeprom_words(inline)
        self.assertEqual(packed_trace["trial"], 0)
        self.assertEqual(packed_trace["restoration"]["blocks"], [guard, match])

    def test_eeprom_backup_and_prefill_divergence(self):
        backup = decode.decode_eeprom_words([5, 591, 64, 16, 64, 0xff020304, 0x05060708])
        self.assertEqual(backup["start_block"], 16)
        self.assertEqual(backup["blocks"], ["ff02030405060708"])
        with self.assertRaisesRegex(ValueError, "backup extent"):
            decode.decode_eeprom_words([5, 591, 64, 64, 64, 0, 0])

        words = [4, 595, 64, 0, 0x03070230, 0x30808, 0x01000000, 0x01020304, 0x05060708,
                 0xff020304, 0x05060708, 0x00020304, 0x05060708, 0x01020304, 0x05060708]
        failure = decode.decode_eeprom_words(words)["records"][0]
        self.assertEqual((failure["block"], failure["order"]), (0x30, 2))
        self.assertEqual(failure["write_ack"], {"flags": 1, "reply": "00"})
        self.assertEqual(failure["sent"], failure["expected"])
        self.assertEqual([read["flags"] for read in failure["reads"]], [8, 8])
        self.assertNotEqual(failure["reads"][0]["reply"], failure["reads"][1]["reply"])
        self.assertNotEqual(failure["reads"][0]["prefill"], failure["reads"][1]["prefill"])

    def test_eeprom_probe_preserves_an_upper_bound_before_a_second_ack(self):
        words = [1, 597, 256, 5, 59, 0x01000000, 0x0300c000, 1, 0, 0, 2, 1,
                 0x0300c080, 0x0300c080, 0x0300c000,
                 80, 85, 100, 105, 110, 115, 160, 165, 200, 205, 250, 255,
                 260, 265, 300, 305, 260, 265, 800, 805, 0, 0x30, 7]
        earliest_ready = decode.decode_eeprom_words(words)
        self.assertTrue(earliest_ready["second_write_accepted"])
        self.assertEqual(earliest_ready["upper_count"], 65)
        self.assertIsNone(earliest_ready["lower_count"])
        self.assertEqual(earliest_ready["target_block"], 0x30)

        words[4] |= 4
        words[6] |= 0x80
        still_busy = decode.decode_eeprom_words(words)
        self.assertEqual(still_busy["lower_count"], 5)
        self.assertEqual(still_busy["upper_count"], 705)

        old = decode.decode_eeprom_words(words[:35])
        self.assertNotIn("target_block", old)
        self.assertEqual(old["probe_reply"], "00")

    def test_eeprom_probe_readback_keeps_raw_failed_read(self):
        words = [2, 597, 64, 0x30, 0x31, 13, 12000,
                 0, 1, 0, 2, 0, 3, 0, 4, 0, 3, 0xffffffff, 0xffffffff, 0, 3, 0, 2,
                 0x30, 0x108, 100, 200, 0x188, 201, 300, 0x108, 400, 500, 0x108, 501, 600, 0]
        trace = decode.decode_eeprom_words(words)
        first, second = trace["targets"]
        self.assertEqual(first["probe_payload"], "0000000000000004")
        self.assertIsNone(second["probe_payload"])
        self.assertIsNone(second["first_ready"])
        self.assertEqual(second["first_ready_transfer"]["reply"], "ffffffffffffffff")
        self.assertEqual(second["first_ready_transfer"]["flags"], 0x88)
        self.assertEqual(second["late_transfer"]["rd_irq_hi"], 600)

    def test_round_trip(self):
        pages = decode.decode_export(self.data)
        self.assertEqual(len(pages), 2)
        self.assertEqual(pages[0]["generation"], 7)
        exact, timing = pages[0]["results"]
        self.assertEqual(exact, {"id": 3, "kind": "match", "value": 42, "expected": 42})
        self.assertEqual(timing, {"id": 8, "kind": "timing", "value": -20, "lower": -10, "upper": 5,
                                  "from_center": -17, "outside": -10})
        self.assertEqual(pages[1]["results"][0]["epc"], 0x80001000)
        self.assertEqual(pages[1]["results"][1], {"id": 1517, "kind": "observed", "value": 163058,
                                                 "observed_lower": 163020, "observed_upper": 163097})

    def test_signed_observed_intervals(self):
        for test_id in (19, 174, 3999):
            for value, lower, upper in ((118, -2344, 2580), (-1158, -4897, 2580),
                                        (-4960, -18787, -2000), (4960, 2000, 18787),
                                        (0, 0, 0)):
                with self.subTest(test_id=test_id, value=value, lower=lower, upper=upper):
                    row, = decode.decode(observation_packet(test_id, value, lower, upper))["results"]
                    self.assertEqual(row, {"id": test_id, "kind": "observed", "value": value,
                                           "observed_lower": lower, "observed_upper": upper})

    def test_observed_interval_validation(self):
        for value, lower, upper in ((-10, -9, 1), (2, -9, 1), (-1, 1, -9), (1, 0, 0)):
            with self.subTest(value=value, lower=lower, upper=upper):
                with self.assertRaisesRegex(ValueError, "Invalid observed interval"):
                    decode.decode(observation_packet(19, value, lower, upper))

        # These words straddle the sign bit in a valid unsigned interval.
        row, = decode.decode(observation_packet(1517, 0x80000000, 0x7fffffff, 0x80000001))["results"]
        self.assertEqual(row, {"id": 1517, "kind": "observed", "value": 0x80000000,
                               "observed_lower": 0x7fffffff, "observed_upper": 0x80000001})
        with self.assertRaisesRegex(ValueError, "Invalid observed interval"):
            decode.decode(observation_packet(1517, 118, -2344, 2580))

        corrupted = bytearray(observation_packet(19, 118, -2344, 2580))
        corrupted[decode.HEADER.size + 3] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.decode(corrupted)

    def test_c_summary_round_trip(self):
        summary = decode.decode(self.encoded_summary)
        self.assertEqual(summary["type"], "summary")
        self.assertEqual(summary["generation"], 7)
        self.assertEqual(summary["total"], 4)
        self.assertEqual(summary["build"], "Git 1234abcdef")
        self.assertEqual({k: v for k, v in summary["counts"].items() if v},
                         {"match": 1, "timing_out": 1, "fault": 1, "observed": 1})

    def test_summary_skip_reasons_and_missing_observations(self):
        values = tuple(map(int, self.skip_summary.split()))
        self.assertEqual(values, (10, 8, 1, 1, 4, 2, 4))

    def test_fault_and_corruption(self):
        corrupted = bytearray(self.data)
        corrupted[20] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            decode.decode_export(corrupted)
        with self.assertRaisesRegex(ValueError, "truncated"):
            decode.decode_export(self.data[:decode.PAGE_BYTES])

    def test_optical_sampling(self):
        first = self.data[:decode.PAGE_BYTES]
        self.assertEqual(decode.optical(OpticalFrame(first)), first)
        with self.assertRaises(ValueError):
            decode.optical(OpticalFrame(first), dx=5)

    def test_summary_optical_sampling(self):
        packet = summary_packet()
        self.assertEqual(decode.optical(OpticalFrame(packet)), packet)
        self.assertEqual(decode.decode(packet), {
            "type": "summary", "generation": 0x01020304, "total": 45,
            "counts": {"match": 1, "different": 2, "timing_in": 3, "timing_out": 4,
                       "observed": 5, "skipped": 6, "expected_fault": 7, "fault": 8, "pending": 9},
        })

    def test_summary_validation(self):
        corrupt = bytearray(summary_packet())
        corrupt[20] ^= 1
        with self.assertRaisesRegex(ValueError, "summary checksum"):
            decode.decode(corrupt)
        with self.assertRaisesRegex(ValueError, "sum to total"):
            decode.decode(summary_packet(total=46))
        with self.assertRaisesRegex(ValueError, "summary version"):
            decode.decode(summary_packet(version=9))
        with self.assertRaisesRegex(ValueError, "summary page size"):
            decode.decode(summary_packet()[:-1])

    def test_summary_outside_ram_exports(self):
        summary = summary_packet()
        for data in (summary, self.data[:decode.PAGE_BYTES] + summary):
            with self.subTest(first_magic=data[:4]):
                with self.assertRaisesRegex(ValueError, "summary.*RAM export"):
                    decode.decode_export(data)
        header = struct.pack(">4sIII", b"AC64", 1, 0x01020304, 1)
        with self.assertRaisesRegex(ValueError, "summary.*RAM export"):
            decode.decode_block(header + summary)

    def test_ram_block_header(self):
        header = struct.pack(">4sIII", b"AC64", 1, 7, 2)
        self.assertEqual(decode.decode_block(header + self.data), decode.decode_export(self.data))
        with self.assertRaisesRegex(ValueError, "disagree"):
            decode.decode_block(header[:11] + b"\x08" + header[12:] + self.data)

    def test_identified_suite_summary_and_first_optical_grid(self):
        size = decode.PAGE_BYTES
        summary = self.identified[:size]
        decoded = decode.optical_pages(OpticalFrame(summary))[0]
        identity = decoded["identity"]
        self.assertEqual((identity["rom_crc1"], identity["rom_crc2"]), ("10203040", "aabbccdd"))
        self.assertEqual(identity["ram_bytes"], 0x800000)
        self.assertEqual(identity["cpu_prid"], 0xb22)
        self.assertEqual(identity["cpu_fcr0"], 0xa00)
        self.assertEqual(identity["controller_mask"], 5)
        self.assertEqual(identity["controller_styles"], [1, 0, 2, 0])
        self.assertEqual(identity["flashcart"]["firmware_revision"], 2)
        self.assertEqual(identity["flashcart"]["firmware_version"], 0x20014)
        self.assertIsNone(identity["flashcart"]["usb_status"])
        summary_size = decode.SUMMARY_SIZES[6]
        offsets = [6, 6 + summary_size, 6 + summary_size + 48]
        packed = bytes(6) + summary[:summary_size] + self.data[:48] + self.data[size:size + 48]
        pages = decode.packed_payload_pages(offsets, packed)
        self.assertEqual(pages, [decoded, *decode.decode_export(self.data)])
        collector = decode_video.Collector()
        for page in pages:
            collector.add(page, 0)
        self.assertEqual(collector.report()[0]["summary"]["identity"], identity)
        header = decode.RAM_HEADER.pack(b"AC64", 2, 7, 2)
        self.assertEqual(decode.decode_block(header + summary + self.data)[0]["identity"], identity)

    def test_trace_identity_matches_payload_in_either_order(self):
        ident = self.identified[decode.PAGE_BYTES:]
        decoded = decode.optical_pages(OpticalFrame(ident))[0]
        self.assertEqual(decoded["type"], "trace_identity")
        collector = decode_video.Collector()
        for i in range(0, len(self.trace), decode.PAGE_BYTES):
            collector.add(decode.decode(self.trace[i:i + decode.PAGE_BYTES]), 1)
        collector.add(decoded, 2)
        trace, = collector.trace_report(None)
        self.assertTrue(trace["complete"])
        self.assertEqual(trace["identity"], decoded["identity"])
        self.assertEqual(trace["identity"]["build"], "Git 123abcd")
        self.assertEqual(trace["identity"]["cpu_prid"], 0xb22)
        self.assertEqual(trace["identity"]["cpu_fcr0"], 0xa00)

    def test_legacy_capture_identity(self):
        size = decode.PAGE_BYTES
        packets = ((self.identified[:size], decode.SUMMARY_SIZES, (4, 5)),
                   (self.identified[size:], decode.TRACE_IDENTITY_SIZES, (1, 2)))
        for current, sizes, versions in packets:
            for has_prid, version in enumerate(versions):
                with self.subTest(magic=current[:4], version=version):
                    payload = bytearray(current[:sizes[version] - 4])
                    payload[4] = version
                    legacy = payload + struct.pack(">I", zlib.crc32(payload))
                    identity = decode.decode(legacy.ljust(size, b"\0"))["identity"]
                    self.assertEqual(identity["build"], "Git 123abcd")
                    if has_prid:
                        self.assertEqual(identity["cpu_prid"], 0xb22)
                    else:
                        self.assertNotIn("cpu_prid", identity)
                    self.assertNotIn("cpu_fcr0", identity)

    def test_text_qualification(self):
        transcript = (
            "ACCU64/1 BEGIN 1 4\n"
            "ACCU64/1 1 EXPECTED 00000024 80000000 ffffffff Expected BREAK\n"
            "ACCU64/1 2 MATCH 00000001 00000001 00000001 Cleanup\n"
            "ACCU64/1 3 TIMING 98 97 98 +1 +0 Expected phase\n"
            "ACCU64/1 139 DIFFERENT 00000002 00000000 00000000 Inherited VI\n"
            "ACCU64/1 END 1\n"
        )
        _, rows = check_text.batches(transcript)[0]
        self.assertEqual([issue[0] for issue in check_text.issues(rows)], [139])
        self.assertEqual(check_text.issues(rows, [139]), [])
        rows[2] = ("DIFFERENT", (0, 1, 0), "Cleanup")
        self.assertTrue(check_text.issues(rows, [139]))
        del rows[2]
        self.assertEqual(check_text.issues(rows, [139]), [])
        rows[1] = ("DIFFERENT", (0, 0xAC640001, 0), "Expected BREAK")
        self.assertIn("RECOVERY CONTROL INCOMPLETE",
                      [issue[1] for issue in check_text.issues(rows, [139])])
        with self.assertRaisesRegex(ValueError, "row count"):
            check_text.batches(transcript.replace("BEGIN 1 4", "BEGIN 1 5"))

    def test_reference_timings_track_units_and_controller_mask(self):
        reference = {
            412: ("OBSERVED", (1464 << 16, 0, 0), "DACRATE"),
            524: ("OBSERVED", (0x03010000, 0, 0), "batch"),
            529: ("OBSERVED", (0x0F010000, 0, 0), "batch upper"),
            584: ("OBSERVED", (0x03011000, 0, 0), "2.3 us batch"),
        }
        target = {
            412: ("OBSERVED", ((1464 << 16) + 16384, 0, 0), "DACRATE"),
            524: ("OBSERVED", (0x0300FFFF, 0, 0), "batch"),
            529: ("OBSERVED", (0x00010001, 0, 0), "batch upper"),
            584: ("OBSERVED", (0x03011001, 0, 0), "2.3 us batch"),
        }
        lines = list(check_text.reference_timings(target, [reference]))
        self.assertIn("Count/frame 1464.250000", lines[0])
        self.assertIn("outside +0.250000", lines[0])
        self.assertIn("mask 3 Count 65535", lines[1])
        self.assertIn("outside -1", lines[1])
        self.assertIn("no matching reference", lines[2])
        self.assertIn("mask 3 Count 69633", lines[3])
        self.assertIn("outside +1", lines[3])

    def test_compare_batch_outcomes(self):
        first = {
            1: ("EXPECTED", (0x24, 0x80000000, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
            3: ("TIMING", (97, 97, 98, 0, 0), "timing"),
            4: ("OBSERVED", (0, 0, 0), "sample"),
        }
        second = {
            4: ("OBSERVED", (1, 0, 0), "sample"),
            3: ("TIMING", (98, 97, 98, 1, 0), "timing"),
            2: first[2],
            1: ("EXPECTED", (0x8024, 0x80000000, 0xFFFFFFFF), "BREAK"),
        }
        self.assertEqual(list(check_text.changed_outcomes(first, second)), [])
        second[2] = ("MATCH", (2, 2, 2), "cleanup")
        second[3] = ("TIMING", (99, 97, 98, 2, 1), "timing")
        del second[4]
        second[5] = ("SKIPPED", (1, 0, 0), "new")
        self.assertEqual([id for id, *_ in check_text.changed_outcomes(first, second)], [2, 3, 4, 5])

    def test_memory_reference_signed_differences_and_unsigned_windows(self):
        reference = {
            900: ("OBSERVED", (40, 0, 0), "control min"),
            904: ("OBSERVED", (0xFFFFFFFE, 0, 0), "delta min"),
            905: ("OBSERVED", (3, 0, 0), "delta max"),
        }
        target = {
            900: ("OBSERVED", (41, 0, 0), "control min"),
            904: ("OBSERVED", (0xFFFFFFFC, 0, 0), "delta min"),
            905: ("OBSERVED", (4, 0, 0), "delta max"),
            965: ("OBSERVED", (0xFFFFFFFF, 0, 0), "VI delta max"),
            970: ("OBSERVED", (0xFFFFFFFD, 0, 0), "refresh delta min"),
            972: ("OBSERVED", (20, 0, 0), "edge uncertainty"),
            998: ("OBSERVED", (0xFFFFFFFF, 0, 0), "SI delta max"),
            840: ("OBSERVED", (0xFFFFFFFE, 0, 0), "mix delta min"),
            851: ("OBSERVED", (36, 0, 0), "mix edge uncertainty"),
        }
        lines = list(check_text.reference_timings(target, [reference]))
        self.assertIn("Count/window 41 range 40–40 offset +1 outside +1", lines[0])
        self.assertIn("Count/window -4 range -2–-2 offset -2 outside -2", lines[1])
        self.assertIn("Count/window 4 range 3–3 offset +1 outside +1", lines[2])
        self.assertIn("Count/window -1 (no matching reference)", lines[3])
        self.assertIn("Count/window -3 (no matching reference)", lines[4])
        self.assertIn("Count 20 (no matching reference)", lines[5])
        self.assertIn("Count/window -1 (no matching reference)", lines[6])
        self.assertIn("Count/window -2 (no matching reference)", lines[7])
        self.assertIn("Count 36 (no matching reference)", lines[8])

    def test_refresh_contention_reference_units(self):
        for base in (1100,1200):
            rows = {base: ("OBSERVED", (500, 0, 0), "refresh.cached-load.off.min"),
                    base+4: ("OBSERVED", (0xfffffffe, 0, 0), "refresh.cached-load.delta.min"),
                    base+29: ("OBSERVED", (40, 0, 0), "refresh.rdp-fill.delta.max")}
            observations = list(check_text.timing_observations(rows))
            self.assertEqual([x[2] for x in observations], [500, -2, 40])
            self.assertTrue(all("Count/window" in line for line in check_text.reference_timings(rows, [rows])))
        self.assertEqual(list(check_text.timing_observations(
            {1100: ("OBSERVED", (1,0,0), "rdp.texture-load")})),[])

    def test_fast_mode_only_accepts_declared_omissions(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
            378: ("SKIPPED", (0x20000, 0, 0), "long RDP run"),
            412: ("SKIPPED", (0x20000, 0, 0), "long audio"),
            415: ("SKIPPED", (0x20000, 0, 0), "long audio"),
            824: ("SKIPPED", (0x20000, 0, 0), "extended"),
            835: ("SKIPPED", (0x20000, 0, 0), "extended"),
        }
        self.assertEqual(len(check_text.issues(rows)), 5)
        self.assertEqual(check_text.issues(rows, allow_fast=True), [])
        rows[825] = ("SKIPPED", (1, 0, 0), "setup failed")
        rows[801] = ("SKIPPED", (0x20000, 0, 0), "shared long cohort")
        rows[872] = ("SKIPPED", (0x20000, 0, 0), "wrong group")
        rows[414] = ("SKIPPED", (1, 0, 0), "audio setup failed")
        rows[421] = ("SKIPPED", (0x20000, 0, 0), "short audio")
        rows[417] = ("SKIPPED", (0x20000, 0, 0), "required divider check")
        self.assertEqual({r[0] for r in check_text.issues(rows, allow_fast=True)},
                         {414, 417, 421, 825, 872})

    def test_short_default_replacements(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
            417: ("SKIPPED", (0x100000, 0, 0), "full divider"),
            853: ("SKIPPED", (0x100000, 0, 0), "full phase maximum"),
            421: ("SKIPPED", (0x100000, 0, 0), "short divider"),
            864: ("OBSERVED", (0xFFFFFFFE, 0, 0), "short contention delta"),
            889: ("OBSERVED", (300, 0, 0), "short phase maximum"),
        }
        self.assertEqual({r[0] for r in check_text.issues(rows)}, {421})
        timing = list(check_text.reference_timings(rows, [rows]))
        self.assertIn("Count/window -2", timing[0])
        self.assertIn("Count 300", timing[1])

    def test_intentional_copy_batch_exclusion(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
            306: ("SKIPPED", (0x40000, 0, 0), "COPY stall"),
            307: ("SKIPPED", (0x40000, 0, 0), "COPY32 aligned"),
            308: ("SKIPPED", (0x40000, 0, 0), "COPY32 offset"),
        }
        cases = (306, 307, 308, 1102, 1103, 1104, 1105, 1107, 1109, *range(1320, 1339))
        for test_id in cases[3:]:
            rows[test_id] = ("SKIPPED", (0x40000, 0, 0), "COPY16 opcode 0D")
        self.assertEqual(check_text.issues(rows), [])
        for test_id in cases:
            rows[test_id] = ("SKIPPED", (1, 0, 0), "DPC unavailable")
        self.assertEqual([r[0] for r in check_text.issues(rows)], list(cases))

    def test_cold_probe_report_checks_the_selected_row_without_recovery_control(self):
        rows = {1350: ("MATCH", (0, 0, 0), "boot.dpc-start")}
        self.assertEqual(check_text.issues(rows), [])
        rows[1350] = ("DIFFERENT", (4, 0, 0), "boot.dpc-start")
        self.assertEqual([r[0] for r in check_text.issues(rows)], [1350])
        rows[1340] = ("MATCH", (0, 0, 0), "cpu.dcache-victim")
        self.assertEqual([r[0] for r in check_text.issues(rows)], [1350, 1])

    def test_boot_fixture_skip_leaves_overlay_errors_visible(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            1357: ("SKIPPED", (0x1000000, 0, 0), "memory.rdram-mode-auto"),
            1358: ("SKIPPED", (0x400000, 0, 0), "memory.rdram-mode-settle"),
            1359: ("SKIPPED", (0x20000000, 0, 0), "memory.rdram-mode-access"),
        }
        self.assertEqual([r[0] for r in check_text.issues(rows)], [1358, 1359])

    def test_visible_resume_skip_requires_a_non_ntsc_capture(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            1158: ("SKIPPED", (0x10000000, 0, 0), "rdp.rsp-visible-yield-resume"),
        }
        self.assertEqual([r[0] for r in check_text.issues(rows)], [1158])
        for region in (0, 1, 2):
            rows[161] = ("OBSERVED", (region, 0, 0), "boot.main.tv_type")
            self.assertEqual([r[0] for r in check_text.issues(rows)], [1158] if region == 1 else [])

    def test_reset_vi_validation_is_opt_in(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            183: ("OBSERVED", (625, 0, 0), "boot.entry.inherited-vi-v-sync"),
            184: ("OBSERVED", (0x7ff, 0, 0), "boot.entry.inherited-vi-h-sync"),
        }
        self.assertEqual(check_text.issues(rows), [])
        self.assertEqual([r[0] for r in check_text.issues(rows, require_reset_vi=True)], [183, 185])
        rows[183] = ("OBSERVED", (0, 0, 0), "boot.entry.inherited-vi-v-sync")
        rows[185] = ("OBSERVED", (0, 0, 0), "boot.entry.inherited-vi-leap")
        self.assertEqual(check_text.issues(rows, require_reset_vi=True), [])

    def test_memory_map_batch_exclusion_is_limited_to_manual_cases(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
        }
        for test_id in range(1239, 1302):
            rows[test_id] = ("SKIPPED", (0x40000, 0, 0), "memory map")
        required = [1239, *range(1240, 1251), 1252, 1253,
                    1254, 1255, 1256, 1257, *range(1260, 1268), *range(1276, 1289),
                    1291, 1292, 1293, 1296, 1297, 1301]
        self.assertEqual([r[0] for r in check_text.issues(rows)], required)
        rows[1251] = ("SKIPPED", (1, 0, 0), "setup failed")
        self.assertEqual([r[0] for r in check_text.issues(rows)], sorted([*required, 1251]))
        rows[1258] = ("DIFFERENT", (1, 0, 0), "unmapped load returned")
        self.assertEqual([r[0] for r in check_text.issues(rows)], sorted([*required, 1251, 1258]))
        rows[1300] = ("SKIPPED", (1, 0, 0), "SP unavailable")
        self.assertEqual([r[0] for r in check_text.issues(rows)], sorted([*required, 1251, 1258, 1300]))

    def test_cold_restart_skip_uses_the_registered_policy(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2873: ("SKIPPED", (0x40000, 0, 0), "RI disable at BANK edge"),
            2872: ("SKIPPED", (0x40000, 0, 0), "required probe"),
        }
        self.assertEqual([row[0] for row in check_text.issues(rows)], [2872])
        rows[2873] = ("SKIPPED", (1, 0, 0), "setup failed")
        self.assertEqual({row[0] for row in check_text.issues(rows)}, {2872, 2873})

    def test_only_declared_on_demand_skips_are_expected(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
        }
        for test_id in check_text.ON_DEMAND_IDS:
            rows[test_id] = ("SKIPPED", (0x100000, 0, 0), "on demand")
        rows[1361] = ("SKIPPED", (0x100000, 0, 0), "indexed writeback spacing")
        self.assertEqual(check_text.issues(rows), [])
        rows[1361] = ("SKIPPED", (1, 0, 0), "setup failed")
        rows[547] = ("SKIPPED", (0x100000, 0, 0), "required rapid polling")
        rows[570] = ("SKIPPED", (0x801, 0, 0), "missing fixture")
        rows[575] = ("DIFFERENT", (1, 0, 0), "bad fixture data")
        self.assertEqual({r[0] for r in check_text.issues(rows)}, {547, 570, 575, 1361})

    def test_descriptor_owned_on_demand_skips(self):
        rows = {1: ("EXPECTED", (0x24, 0, 0), "BREAK")}
        # Current descriptors must work without editing a second host ID list.
        ids = [r["id"] for r in check_text.TEST_POLICY
               if r["on_demand"]]
        self.assertTrue(ids)
        for test_id in ids:
            rows[test_id] = ("SKIPPED", (0x100000, 0, 0), "stress")
        self.assertEqual(check_text.issues(rows), [])
        rows[ids[0]] = ("SKIPPED", (1, 0, 0), "setup failed")
        self.assertEqual([r[0] for r in check_text.issues(rows)], [ids[0]])

    def test_expansion_skips_require_base_ram_and_an_expansion_case(self):
        rows = {
            1: ("EXPECTED", (0x24, 0, 0), "BREAK"),
            2: ("MATCH", (1, 1, 1), "cleanup"),
            160: ("OBSERVED", (0x400000, 0, 0), "boot.main.memsize"),
            387: ("SKIPPED", (0x200000, 0, 0), "maximal next fetch"),
            1046: ("SKIPPED", (0x200000, 0, 0), "compact next fetch"),
        }
        self.assertEqual({r[0] for r in check_text.issues(rows)}, {1046})
        rows[160] = ("OBSERVED", (0x800000, 0, 0), "boot.main.memsize")
        self.assertEqual({r[0] for r in check_text.issues(rows)}, {387, 1046})
