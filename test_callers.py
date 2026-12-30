import tempfile
import unittest
from pathlib import Path
from callers import analyze

class Callers(unittest.TestCase):
    def test_cross_unit(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'a.cpp').write_text("""DECLARE_REX_FUNC(__imp__XamUserGetXUID);
REX_EXTERN(sub_80000001) {
    // __imp__NetDll_fake(ctx, base);
    sub_80000002(ctx, base);
}
""")
            (root/'b.cpp').write_text("""REX_FUNC(__imp__sub_80000002)
{
    /* XSessionFake(ctx, base); */
    auto text = "NetDll_fake(ctx, base)";
    __imp__NetDll_XNetQosLookup(ctx, base);
}
""")
            self.assertEqual(analyze(root), (2, [('NetDll_XNetQosLookup',
                'sub_80000002', 'b.cpp', 5, 'sub_80000001')]))

if __name__ == '__main__':
    unittest.main()
