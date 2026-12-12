"""Run with the exact inner archives beside prepare.py."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from prepare import FLASH, prepare, profile


class Bench(unittest.TestCase):
    def test_limits(self):
        for v in ('0.01','v0.1','1.0','1.99'):
            self.assertEqual(profile(v), 'early')
        for v in ('3.0','V3.99'):
            self.assertEqual(profile(v), 'rev3')
        for v in ('0.00','0.0','2.0','4.0','3','1.100','3.0x','7B',''):
            with self.assertRaises(ValueError):
                profile(v)

    def test_packages(self):
        for v, name, other in [('0.1','early','rev3'),('3.0','rev3','early')]:
            with TemporaryDirectory() as tmp:
                root = Path(tmp)
                path = root / f'airspace-personal-7b-{name}.zip'
                src = Path(__file__).resolve().parent
                data = (src / path.name).read_bytes()
                for bad in (data[:-1],data[:-1]+bytes([data[-1]^1]),
                            (src / f'airspace-personal-7b-{other}.zip').read_bytes()):
                    path.write_bytes(bad)
                    with self.assertRaises(ValueError):
                        prepare(root, v)
                    self.assertEqual(list(root.iterdir()), [path])
                path.write_bytes(data)
                out = prepare(root, v)
                self.assertEqual({p.name for p in out.iterdir()}, set(FLASH))
                with self.assertRaises(FileExistsError):
                    prepare(root, v)


if __name__ == '__main__':
    unittest.main()
