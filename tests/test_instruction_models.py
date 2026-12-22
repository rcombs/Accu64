import ctypes
from pathlib import Path
import random
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class InstructionModels(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = shutil.which('cc')
        if not compiler:
            raise unittest.SkipTest('host C compiler unavailable')
        scratch = ROOT / '.codex-scratch'
        scratch.mkdir(exist_ok=True)
        cls.scratch = tempfile.TemporaryDirectory(prefix='instruction-model-', dir=scratch)
        cls.addClassCleanup(cls.scratch.cleanup)
        path = Path(cls.scratch.name)
        source = path / 'model.c'
        source.write_text('#include "rsp/rsp_scalar_model.h"\n#include "cpu/cpu_decode_model.h"\n'
                          'uint32_t result(unsigned op, uint32_t a, uint32_t b) '
                          '{return rsp_scalar_result(op,a,b);}\n'
                          'unsigned defined(unsigned fmt,unsigned fn) '
                          '{return semantic_cop1_defined(fmt,fn);}\n')
        library = path / 'model.so'
        subprocess.run([compiler, '-shared', '-fPIC', '-O2', '-I', str(ROOT / 'src'),
                        str(source), '-o', str(library)], check=True, capture_output=True)
        cls.library = ctypes.CDLL(str(library))
        cls.library.result.argtypes = (ctypes.c_uint, ctypes.c_uint32, ctypes.c_uint32)
        cls.library.result.restype = ctypes.c_uint32
        cls.library.defined.argtypes = (ctypes.c_uint, ctypes.c_uint)
        cls.library.defined.restype = ctypes.c_uint

    def test_rsp_overflow_wraps_and_comparison_signedness(self):
        f = self.library.result
        self.assertEqual(f(0x20, 0x7fffffff, 1), 0x80000000)
        self.assertEqual(f(0x22, 0x80000000, 1), 0x7fffffff)
        self.assertEqual(f(0x2a, 0x80000000, 0), 1)
        self.assertEqual(f(0x2b, 0x80000000, 0), 0)
        self.assertEqual(f(0x27, 0x12345678, 0x87654321), 0x688aa886)

    def test_rsp_shift_masking_and_sign_propagation(self):
        f = self.library.result
        self.assertEqual(f(3, 0x80000001, 31), 0xffffffff)
        self.assertEqual(f(2, 0x80000001, 31), 1)
        self.assertEqual(f(4, 0x80000001, 32), 0x80000001)
        self.assertEqual(f(6, 0x80000001, 63), 1)

    def test_rsp_against_arbitrary_precision_arithmetic(self):
        rng = random.Random(0x525350)
        signed = lambda x: x - 2**32 if x & 2**31 else x
        for _ in range(1000):
            a, b = rng.getrandbits(32), rng.getrandbits(32)
            expected = {0x20: a+b, 0x21: a+b, 0x22: a-b, 0x23: a-b,
                        0x24: a & b, 0x25: a | b, 0x26: a ^ b, 0x27: ~(a | b),
                        0x2a: int(signed(a) < signed(b)), 0x2b: int(a < b),
                        0: a << (b & 31), 2: a >> (b & 31), 3: signed(a) >> (b & 31),
                        4: a << (b & 31), 6: a >> (b & 31), 7: signed(a) >> (b & 31)}
            for op, value in expected.items():
                self.assertEqual(self.library.result(op, a, b), value & 0xffffffff,
                                 (hex(op), hex(a), hex(b)))

    def test_cop1_conversions_must_not_be_reserved(self):
        f = self.library.defined
        for fmt in (16, 17):
            for function in (0, 4, 8, 15, 36, 37, 48, 63):
                self.assertTrue(f(fmt, function), (fmt, function))
        self.assertTrue(f(16, 33))  # CVT.D.S
        self.assertTrue(f(17, 32))  # CVT.S.D
        self.assertFalse(f(16, 32))  # CVT.S.S is unimplemented.
        self.assertFalse(f(17, 33))  # CVT.D.D is unimplemented.
        for fmt in (20, 21):
            self.assertEqual([fn for fn in range(64) if f(fmt, fn)], [32, 33])
        for fmt in (0, 18, 19, 22, 31):
            self.assertFalse(any(f(fmt, fn) for fn in range(64)))
