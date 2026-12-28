import tempfile
import unittest
from pathlib import Path
from assets import prepare, repertoire


class Assets(unittest.TestCase):
    def test_source_and_runtime_text(self):
        with tempfile.TemporaryDirectory() as root:
            root = Path(root)
            app = root/"app"
            app.mkdir()
            (app/"a.js").write_text(r"'\u83dc\u{9970}\xB0\uD83D\uDE03'",encoding="utf-8")
            (app/"a.html").write_text(r'餐&#x2212;<style>.s{content:"\2192 "}</style>',encoding="utf-8")
            (root/"extra").write_text("临时",encoding="utf-8")
            chars = repertoire(app,[root/"extra"])
            self.assertTrue(set(map(ord,"菜饰°😃餐−→临时0")).issubset(chars))
            self.assertFalse(any(0xd800 <= cp <= 0xdfff for cp in chars))

    def test_immutable_source(self):
        with tempfile.TemporaryDirectory() as root:
            app = Path(root)/"source"
            app.mkdir()
            (app/"index.html").write_text("original")
            for dest in (app, app/"out", Path(root)):
                with self.assertRaises(ValueError):
                    prepare(app,dest,app)
            self.assertEqual("original",(app/"index.html").read_text())


if __name__ == "__main__":
    unittest.main()
