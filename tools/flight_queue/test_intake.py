import io
import json
import unittest
from unittest.mock import patch
from intake import decode

def record(i=1):
    return json.dumps(dict(id=i, user={"id": 2}, issue_url="issue",
                           created_at="t", updated_at="t", body="data")).encode()+b"\n"

class IntakeTests(unittest.TestCase):
    def read(self, data, complete=True):
        return decode(io.BytesIO(data), pagination_complete=complete)

    def test_valid(self):
        self.assertEqual([r["id"] for r in self.read(record()+record(2))], [1,2])
        self.assertEqual(self.read(b""), [])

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
