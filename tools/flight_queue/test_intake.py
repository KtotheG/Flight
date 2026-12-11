import io
import json
import unittest
from unittest.mock import patch
from intake import decode

def record(i=1, actor=2):
    return json.dumps(dict(id=i, user={"id": actor}, issue_url="issue",
                           created_at="t", updated_at="t", body="data")).encode()+b"\n"

class IntakeTests(unittest.TestCase):
    def read(self, data, complete=True):
        return decode(io.BytesIO(data), pagination_complete=complete)

    def test_valid(self):
        self.assertEqual([r["id"] for r in self.read(record()+record(2))], [1,2])
        self.assertEqual(self.read(b""), [])

    def test_signed_id_boundaries(self):
        maximum = 2**63 - 1
        rows = self.read(record(1, maximum) + record(maximum, 1))
        self.assertEqual([(r["id"], r["user"]["id"]) for r in rows],
                         [(1, maximum), (maximum, 1)])

    def test_invalid_id_rejects_entire_batch(self):
        for bad in (-1, 0, 2**63, 2**80, True, 1.0, "1", None):
            for field, row in (("comment", record(bad)), ("actor", record(2, bad))):
                with self.subTest(field=field, bad=bad), self.assertRaises(ValueError):
                    self.read(record(3) + row + record(4))

    def test_pagination(self):
        for flag in (False, None, 1, "true"):
            with self.subTest(flag=flag), self.assertRaises(ValueError):
                self.read(record(), flag)

    def test_malformed_after_valid(self):
        for bad in (b"{", b"[]", b"\xff", b"\n", b'{"id":1}',
                    b'{"id":NaN}', record(True), record(0)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.read(record()+bad)

    def test_duplicates(self):
        for bad in (record(), record(2).replace(b'"id": 2', b'"id": 2, "id": 2', 1),
                    record(2).replace(b'"user": {"id": 2}', b'"user": {"id": 2, "id": 3}')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.read(record()+bad)

    def test_line_limit(self):
        with patch("intake.MAX_LINE", len(record())):
            self.assertEqual(len(self.read(record())), 1)
            with self.assertRaises(ValueError):
                self.read(record().rstrip()+b"  \n")

    def test_total_limit(self):
        data = record()+record(2)
        with patch("intake.MAX_TOTAL", len(data)):
            self.assertEqual(len(self.read(data)), 2)
            with self.assertRaises(ValueError):
                self.read(data+record(3))

if __name__ == "__main__":
    unittest.main()
