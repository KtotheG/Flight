import unittest
from paired import analyze


def sequence(seq, start, pos=9999):
    events = [f"BEGIN req={seq}", f"FETCH req={seq} status=200",
              f"PUBLISH req={seq} seq={seq} position_ms={pos}",
              f"SUBMIT seq={seq}", f"FRAME seq={seq}"]
    for n, stage in enumerate(events):
        t = start + n * 10
        yield f"runner_ms={10000+2*t} mono_ms={2*t} I ({t}) trial: {stage}"


class Paired(unittest.TestCase):
    def test_slow_emulator_never_rescales_source_age(self):
        data = analyze([*sequence(1, 0), *sequence(2, 4000)])
        self.assertEqual(data['frame'], [(4000,8000)])
        self.assertEqual(data['age'], [81,8081])
        self.assertEqual(data['display'], [(10,20)] * 2)

    def test_missing_submit_keeps_gap(self):
        lines = list(sequence(1, 0))
        del lines[3]
        data = analyze(lines + list(sequence(2, 4000)))
        self.assertEqual(data['unmatched'], [1])
        self.assertEqual(len(data['frame']), 1)
        self.assertEqual(len(data['display']), 1)

    def test_out_of_order(self):
        with self.assertRaises(ValueError):
            analyze([*sequence(1, 4000), *sequence(2, 0)])

    def test_dropped_publication(self):
        data = analyze([*sequence(1,0), *list(sequence(2,4000))[:-1], *sequence(3,8000)])
        self.assertEqual(len(data['begin']), 2)
        self.assertEqual(data['frame'], [(8000,16000)])

    def test_negative_age(self):
        data = analyze([*sequence(1,0,12000), *sequence(2,4000)])
        self.assertEqual(data['age'][0], -1920)

    def test_too_short(self):
        with self.assertRaises(ValueError):
            analyze(sequence(1,0))
