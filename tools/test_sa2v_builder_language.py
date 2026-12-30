"""Exercise first-install language selection without any game data."""
import hashlib
import json
import tempfile
import unittest
import zipfile
from pathlib import Path

import sa2v_builder


class LanguageTest(unittest.TestCase):
    def test_first_install_and_update(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            steam = root / "steam"
            steam.mkdir()
            (steam / "sonic2app.exe").touch()
            config = "save/Config/UserConfig.cfg"
            data = b'<Configs Language="0" Width="960" />'
            entry = dict(out=config, size=len(data), sha256=hashlib.sha256(data).hexdigest(),
                         kind="raw", blob="cfg", first_install=True)
            pack = root / "pack.zip"
            with zipfile.ZipFile(pack, "w") as archive:
                archive.writestr("cfg", data)
                archive.writestr("manifest.json", json.dumps(dict(version="test", entries=[entry])))
            for french in (False, True):
                out = root / ("fr" if french else "en")
                sa2v_builder.convert(str(steam), pack, out, True, french=french)
                expected = data.replace(b'"0"', b'"3"') if french else data
                self.assertEqual((out / config).read_bytes(), expected)
                (out / config).write_bytes(b"existing config")
                sa2v_builder.convert(str(steam), pack, out, False, french=french)
                self.assertEqual((out / config).read_bytes(), b"existing config")
                if french:
                    sa2v_builder.convert(str(steam), pack, out, True, french=True)
                    self.assertEqual((out / config).read_bytes(), b"existing config")


if __name__ == "__main__":
    unittest.main()
