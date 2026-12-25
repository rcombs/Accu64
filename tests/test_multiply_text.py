"""Exercise the actual overlay reporter with complete retained packets."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from tests.test_cop1_multiply import capture
from tools.check_cop1_multiply import decode

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r'''
#include "cpu/semantic.h"
#include "probe_capture.h"
#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
enum { FIRST = 1800, ACCU_probe_packet_BYTES = 0x40000 };
static struct semantic_log logs[10];
static unsigned char scratch[ACCU_probe_packet_BYTES] __attribute__((aligned(16)));
#define ACCU_SCRATCH(name) scratch
static uint64_t pick(bool d, uint32_t a, uint64_t b) { return d ? b : a; }
static struct semantic_cpu init(void) { return (struct semantic_cpu){0}; }
uint32_t accu_cpu_prid(void) { return 0xb22; }
bool semantic_cpu_begin(struct accu_result *r) { (void)r; return true; }
void semantic_cpu_end(void) {}
void semantic_cpu_run(struct semantic_cpu *s, const uint32_t *code, unsigned n)
{ (void)s; (void)code; (void)n; }
const volatile struct semantic_trap *semantic_cpu_trap(void)
{ static struct semantic_trap trap; return &trap; }
void semantic_check(struct semantic_log *l, unsigned a, unsigned f, uint64_t x, uint64_t y)
{ (void)l; (void)a; (void)f; (void)x; (void)y; }
void semantic_reset(struct semantic_log *l, unsigned id) { (void)l; (void)id; }
void semantic_finish(struct accu_result *r, struct semantic_log *l) { (void)r; (void)l; }
void semantic_emit(unsigned id, const struct semantic_log *l, struct text_chunk *c, accu_text_line line)
{ line(c, "SEMANTIC %u %u %u\n", id, l->checks, l->failures); }
void accu_probe_capture(unsigned id, const void *p, size_t n) { (void)id; (void)p; (void)n; }
static const void *current;
static size_t length;
static struct accu_saved_trace *saved;
const void *accu_probe_data(unsigned id, size_t *n) { (void)id; *n = length; return current; }
const struct accu_saved_trace *accu_saved_trace_latest(unsigned id, bool raw)
{ (void)id; (void)raw; return saved; }
#include "cop1/cop1_multiply.inc"
static void line(struct text_chunk *c, const char *fmt, ...)
{
    (void)c;
    char text[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    assert(n > 0 && (size_t)n < sizeof text);
    fputs(text, stdout);
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    /* The test converts packet endianness before passing it to this host. */
    length = fread(scratch, 1, sizeof scratch, stdin);
    current = scratch;
    struct accu_result r = {.kind = ACCU_EQUAL};
    if (!strcmp(argv[1], "saved")) {
        static unsigned char archive[sizeof(struct accu_saved_trace) + sizeof scratch]
            __attribute__((aligned(16)));
        saved = (void *)archive;
        saved->bytes = length;
        memcpy(saved->data, scratch, length);
        current = NULL;
    } else if (!strcmp(argv[1], "missing")) current = NULL;
    else if (!strcmp(argv[1], "skipped")) r.kind = ACCU_SKIPPED;
    else if (!strcmp(argv[1], "pending")) r.kind = ACCU_PENDING;
    accu_cop1_multiply_emit(1809, &r, NULL, line);
}
'''


class MultiplyText(unittest.TestCase):
    def test_actual_reporter_current_archived_and_incomplete(self):
        import struct
        import sys
        from tools.check_semantics import LOG
        from tools.check_cop1_multiply import HEADER, SAMPLE

        def native(raw):
            # C layouts have matching offsets; convert each scalar, no padding.
            prefix = "<" if sys.byteorder == "little" else ">"
            output = struct.pack(prefix + HEADER.format[1:], *HEADER.unpack_from(raw))
            output += struct.pack(prefix + LOG.format[1:], *LOG.unpack_from(raw, HEADER.size))
            for row in SAMPLE.iter_unpack(raw[HEADER.size + LOG.size:]):
                output += struct.pack(prefix + SAMPLE.format[1:], *row)
            return output

        with TemporaryDirectory() as work:
            path = Path(work)
            (path / "rdk.h").write_text("")
            (path / "main.c").write_text(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-Wno-unused-function", "-I", str(path), "-I", str(ROOT / "src"),
                            str(path / "main.c"), "-o", str(path / "test")], check=True)
            for prid in (0xb10, 0xb22):
                raw = capture(prid)
                expected = decode(raw)
                output = subprocess.check_output([path / "test", "current"], input=native(raw))
                self.assertEqual(output, subprocess.check_output([path / "test", "saved"], input=native(raw)))
                rows = [line for line in output.decode().splitlines() if " MUL_ARM " in line]
                self.assertEqual(len(rows), 1068)
                for line, row in zip(rows, expected["rows"], strict=True):
                    fields = dict(word.split("=", 1) for word in line.split() if "=" in word)
                    for key in ("lo", "hi", "expected_lo", "expected_hi", "fcsr"):
                        self.assertEqual(int(fields[key], 16), row[key])
                    self.assertEqual(int(fields["traps"]), row["traps"])
                    self.assertLess(len(line), 512)
                for mode in ("skipped", "pending"):
                    self.assertEqual(subprocess.check_output([path / "test", mode], input=native(raw)), b"")
                for mode, data in (("current", b""), ("current", native(raw)[:-1]),
                                   ("current", bytes(len(raw))), ("missing", native(raw))):
                    output = subprocess.check_output([path / "test", mode], input=data)
                    self.assertIn(b"MUL_UNAVAILABLE", output)
                    self.assertNotIn(b"MUL_ARM", output)
