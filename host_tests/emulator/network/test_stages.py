import unittest
from stages import measure


class StageTest(unittest.TestCase):
    def test_pipeline(self):
        rows = [
            "mono_ms=2 trial: BEGIN req=5",
            "mono_ms=102 runner_ms=9010 trial: FETCH req=5 status=200",
            "mono_ms=120 trial: PUBLISH req=5 seq=1 provider_ms=9000 position_ms=8000 feed=0",
            "mono_ms=140 trial: SUBMIT seq=1",
            "mono_ms=145 trial: FRAME seq=1",
        ]
        self.assertEqual(measure(rows), dict(request=[100], processing=[18], ui_wait=[20],
            display=[5], provider_to_receipt=[10], individual_age_at_provider=[1000]))
        self.assertFalse(measure(rows[1:]))
        with self.assertRaises(ValueError):
            measure(rows[:-1] + ["mono_ms=139 trial: FRAME seq=1"])
        repeated = [s.replace("req=5", "req=6").replace("seq=1", "seq=2") for s in rows]
        self.assertEqual(measure(rows + repeated)["provider_snapshot_step"], [0])
