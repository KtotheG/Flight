import unittest
from selector import ISSUE, OWNER_ID, assignments


def record(**changes):
    return dict(dict(id=1, issue_url=ISSUE, user={'id': OWNER_ID}, created_at='t',
                     updated_at='t', body='FLIGHT/1 ASSIGN P0-A CODEX QUEUE_SELECT'), **changes)


class Selector(unittest.TestCase):
    def test_first_valid_wins_across_pages(self):
        jobs = list(assignments([record(id=3), record(), record(id=2)]))
        self.assertEqual([job['comment'] for job in jobs], [1])
        self.assertEqual(jobs[0]['branch'], 'codex/p0-flight-queue')

    def test_source(self):
        for row in [record(user={'id': 2}), record(issue_url=ISSUE+'0'), record(updated_at='u')]:
            self.assertFalse(list(assignments([row])))

    def test_fields(self):
        for value in ['P0-A CODEX QUEUE_SELECT\nls', '../x CODEX QUEUE_SELECT',
                      'P0-A CHATGPT QUEUE_SELECT', 'A-B CODEX MAIN', 'A-B CODEX QUEUE_SELECT;']:
            self.assertFalse(list(assignments([record(body='FLIGHT/1 ASSIGN '+value)])))

    def test_separate_owner(self):
        row = record(body='FLIGHT/1 ASSIGN D8-A CHATGPT D8_CAPTURE')
        self.assertEqual(next(assignments([row]))['branch'], 'chatgpt/d8-capture')


class Claims(unittest.TestCase):
    def test_restart_and_relabel(self):
        import tempfile
        import sqlite3
        from ledger import claim
        with tempfile.TemporaryDirectory() as directory:
            path = directory + '/ledger.db'
            for first in (True, False):
                db = sqlite3.connect(path)
                try:
                    self.assertEqual(bool(claim(db, [record()], 'CODEX',
                                                'codex/p0-flight-queue', 'P0-A')), first)
                    alias = record(id=4, body='FLIGHT/1 ASSIGN P0-X CODEX QUEUE_SELECT')
                    self.assertIsNone(claim(db, [alias], 'CODEX', 'codex/p0-flight-queue', 'P0-X'))
                finally:
                    db.close()

    def test_branch_and_role(self):
        import sqlite3
        from ledger import claim
        db = sqlite3.connect(':memory:')
        self.assertIsNone(claim(db, [record()], 'CODEX', 'main', 'P0-A'))
        self.assertIsNone(claim(db, [record()], 'CHATGPT', 'codex/p0-flight-queue', 'P0-A'))
        db.close()
