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


class Lifecycle(unittest.TestCase):
    def test_invalid_rows_do_not_poison_stream(self):
        bad = [None, {}, record(id=[]), record(body=None), record(user=None),
               record(id=2**63), record(created_at=[], updated_at=[])]
        self.assertEqual(list(assignments(bad + [record()])), list(assignments([record()])))

    def test_branch_release_and_replay(self):
        import sqlite3
        from ledger import claim, complete
        db = sqlite3.connect(':memory:')
        self.addCleanup(db.close)
        branch = 'codex/p0-flight-queue'
        rows = [record(), record(id=2, body='FLIGHT/1 ASSIGN P0-B CODEX QUEUE_CLAIM')]
        self.assertTrue(claim(db, rows, 'CODEX', branch, 'P0-A'))
        self.assertIsNone(claim(db, rows, 'CODEX', branch, 'P0-B'))
        for role, ref, sha in [('CHATGPT', branch, 'a'*40), ('CODEX', 'main', 'a'*40),
                               ('CODEX', branch, 'bad')]:
            self.assertFalse(complete(db, role, ref, 'P0-A', sha))
        self.assertTrue(complete(db, 'CODEX', branch, 'P0-A', 'a'*40))
        self.assertFalse(complete(db, 'CODEX', branch, 'P0-A', 'b'*40))
        self.assertIsNone(claim(db, rows, 'CODEX', branch, 'P0-A'))
        self.assertTrue(claim(db, rows, 'CODEX', branch, 'P0-B'))
