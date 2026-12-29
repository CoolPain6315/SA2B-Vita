import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location('jt_dispatch', ROOT / 'tools/x87sem/jt_dispatch.py')
jt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(jt)

class RecursiveEntryTests(unittest.TestCase):
    def test_real_body_survives_module_filter(self):
        src = '''define ptr @sub_1000.2(ptr noalias %state, i32 %program_counter, ptr noalias %memory) {
  %r = call ptr @sub_1000.3(ptr %state, i32 4096, ptr %memory)
  ret ptr %r
}
define ptr @sub_2000(ptr noalias %state, i32 %program_counter, ptr noalias %memory) {
  %r = tail call ptr @sub_1000.2(ptr %state, i32 4096, ptr %memory)
  ret ptr %r
}
declare ptr @sub_1000.3(ptr noalias, i32, ptr noalias)
'''
        fixed, kept = jt.preserve_recursive_entry(src, 0x1000, 0x2000)
        self.assertTrue(kept)
        self.assertIn('define ptr @jt_body_1000(', fixed)
        self.assertEqual(fixed.count('call ptr @jt_body_1000('), 2)
        self.assertNotIn('declare ptr @jt_body_1000', fixed)
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'module.ll'
            p.write_text(fixed)
            subprocess.run([sys.executable, str(ROOT / 'tools/x87sem/glue/fix_module.py'), str(p), '0x2000'], check=True)
            self.assertIn('define ptr @jt_body_1000(', p.read_text())

    def test_rejects_discarded_entry_instead_of_self_recursion(self):
        src = '''declare ptr @sub_1000(ptr noalias, i32, ptr noalias)
define ptr @sub_2000(ptr noalias %state, i32 %program_counter, ptr noalias %memory) {
  %NEXT_PC = alloca i32
  %PC = alloca i32
  store i32 %program_counter, ptr %NEXT_PC
  br label %1
1:
  %a = load i32, ptr %NEXT_PC
  store i32 %a, ptr %PC
  %b = add i32 %a, 5
  %c = sub i32 %b, 4101
  store i32 %c, ptr %NEXT_PC
  br label %2
2:
  %d = load i32, ptr %NEXT_PC
  store i32 %d, ptr %PC
  %r = tail call ptr @sub_1000(ptr %state, i32 %d, ptr %memory)
  ret ptr %r
}
'''
        with self.assertRaisesRegex(SystemExit, 'calls itself without executing its body'):
            jt.rewrite(src, 0x1000, 0x2000, [])

if __name__ == '__main__':
    unittest.main()
