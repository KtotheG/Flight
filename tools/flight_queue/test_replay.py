"""Independent negative tests for successor and publication boundaries."""
import sqlite3
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from ledger import claim, complete, published
from test_queue import record

OWNER = ('CODEX', 'codex/p0-flight-queue')
HEAD = 'a' * 40
NEXT = 'b' * 40
REF = 'refs/heads/' + OWNER[1]


def event(i, ticket, package='QUEUE_SELECT', role='CODEX'):
    return record(id=i, body=f'FLIGHT/1 ASSIGN {ticket} {role} {package}')


class ReplayNegative(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = directory.name + '/ledger.db'
        self.db = sqlite3.connect(self.path)
        self.addCleanup(self.db.close)
        self.assertTrue(claim(self.db, [event(10, 'P0-A')], *OWNER, 'P0-A'))

    def snapshot(self):
        return tuple(tuple(self.db.execute(f'SELECT * FROM {table} ORDER BY ticket'))
                     for table in ('claims', 'completed'))

    def test_predecessor_mismatch(self):
        self.assertTrue(complete(self.db, *OWNER, 'P0-A', HEAD))
        before = self.snapshot()
        for row, owner, ticket, parent in [
            (event(11, 'P0-B', 'QUEUE_CLAIM'), OWNER, 'P0-B', 'P0-A'),
            (event(11, 'P0-B', 'D8_CAPTURE', 'CHATGPT'),
             ('CHATGPT', 'chatgpt/d8-capture'), 'P0-B', 'P0-A'),
            (event(9, 'P0-B'), OWNER, 'P0-B', 'P0-A'),
            (event(11, 'P0-B'), OWNER, 'P0-B', 'P0-Z'),
        ]:
            with self.subTest(row=row, parent=parent):
                self.assertIsNone(claim(self.db, [row], *owner, ticket, parent))
                self.assertEqual(self.snapshot(), before)

    def test_replay_after_reopen(self):
        self.assertTrue(complete(self.db, *OWNER, 'P0-A', HEAD))
        child = event(11, 'P0-B')
        self.assertTrue(claim(self.db, [child], *OWNER, 'P0-B', 'P0-A'))
        self.assertTrue(complete(self.db, *OWNER, 'P0-B', NEXT))
        before = self.snapshot()
        with sqlite3.connect(self.path) as reopened:
            self.assertIsNone(claim(reopened, [child], *OWNER, 'P0-B', 'P0-A'))
            self.assertIsNone(claim(reopened, [event(12, 'P0-C')], *OWNER,
                                    'P0-C', 'P0-A'))
            self.assertIsNone(claim(reopened, [event(11, 'P0-C')], *OWNER,
                                    'P0-C', 'P0-B'))
            self.assertFalse(complete(reopened, *OWNER, 'P0-B', HEAD))
        self.assertEqual(self.snapshot(), before)

    @patch('ledger.subprocess.run')
    def test_remote_errors_leave_claim_active(self, run):
        before = self.snapshot()
        for error in (OSError('unavailable'),
                      subprocess.CalledProcessError(2, ['git']),
                      subprocess.TimeoutExpired(['git'], 20)):
            with self.subTest(error=type(error).__name__):
                run.side_effect = error
                self.assertFalse(published(self.db, *OWNER, 'P0-A', HEAD))
                self.assertEqual(self.snapshot(), before)
                self.assertIsNone(claim(self.db, [event(11, 'P0-B', 'QUEUE_CLAIM')],
                                        *OWNER, 'P0-B'))
        run.side_effect = None
        run.return_value.stdout = HEAD + '\t' + REF + '\n'
        self.assertTrue(published(self.db, *OWNER, 'P0-A', HEAD))
        run.assert_called_with(
            ['git', 'ls-remote', '--exit-code', '--refs',
             'https://github.com/KtotheG/Flight.git', REF],
            capture_output=True, text=True, timeout=20, check=True)

    @patch('ledger.subprocess.run')
    def test_remote_wrong_ref_and_duplicate_completion(self, run):
        before = self.snapshot()
        run.return_value.stdout = HEAD + '\trefs/heads/main\n'
        self.assertFalse(published(self.db, *OWNER, 'P0-A', HEAD))
        self.assertEqual(self.snapshot(), before)
        run.return_value.stdout = HEAD + '\t' + REF + '\n'
        self.assertTrue(published(self.db, *OWNER, 'P0-A', HEAD))
        after = self.snapshot()
        self.assertFalse(published(self.db, *OWNER, 'P0-A', HEAD))
        self.assertEqual(self.snapshot(), after)


if __name__ == '__main__':
    unittest.main()
