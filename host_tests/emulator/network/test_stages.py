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

    def test_http_phases(self):
        rows = ["BEGIN req=5", "OPEN", "CONNECTED", "HEADERS", "FETCH req=5 status=200",
                "PUBLISH req=5 seq=1 provider_ms=1000 position_ms=900 feed=0",
                "SUBMIT seq=1", "FRAME seq=1"]
        result = measure(f"mono_ms={i * 10} runner_ms=2000 trial: {event}"
                         for i, event in enumerate(rows))
        for phase in ("open_including_dns_tcp_tls_write", "response_headers", "body_and_cleanup"):
            self.assertEqual(result[phase], [10])

    def test_snapshot(self):
        from compare import snapshot
        for now in (1700000000, 1700000000000):
            stamp, tracks = snapshot({"now": now, "ac": [
                {"hex": "a", "lat": 0, "lon": 0, "seen_pos": 1.25},
                {"hex": "b", "lat": 0, "lon": 0, "seen_pos": 61}]})
            self.assertEqual(stamp, 1700000000000)
            self.assertEqual(tracks, {"a": stamp - 1250})

    def test_separate_clocks(self):
        result = measure([
            "mono_ms=20 I (10) trial: BEGIN req=1",
            "mono_ms=25 trial: FETCH req=1 status=0",
            "mono_ms=16020 I (4010) trial: BEGIN req=2",
            "mono_ms=17020 I (10) trial: BEGIN req=1",
            "mono_ms=18020 trial: BEGIN req=2",
            "mono_ms=19020 I (2010) trial: BEGIN req=3",
        ])
        self.assertEqual(result["device_begin_gap"], [4000])
        self.assertEqual(result["runner_begin_gap"], [16000])
        self.assertEqual(result["runner_minus_device_gap"], [12000])

    def test_age_summary(self):
        from compare import age_summary, snapshot
        self.assertEqual(age_summary(0, {}), (None, None, 0, 0))
        self.assertEqual(age_summary(6000, dict(a=6001, b=6000, c=1000, d=999)),
                         (2500, 5001, 2, 1))
        _, tracks = snapshot({"now": 1700000000, "ac": [
            {"hex": "x", "lat": 0, "lon": 0, "seen_pos": False}]})
        self.assertEqual(tracks, {})
