import sqlite3
import subprocess
import unittest
from unittest.mock import patch

from ledger import claim, published
from test_queue import record

HEAD = 'a' * 40
BRANCH = 'codex/p0-flight-queue'
REF = 'refs/heads/' + BRANCH


class Provenance(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        self.addCleanup(self.db.close)
        self.owner = ('CODEX', BRANCH)
        self.assertTrue(claim(self.db, [record()], *self.owner, 'P0-A'))

    @patch('ledger.subprocess.run')
    def test_closed(self, git):
        for output in ['', HEAD + '\trefs/heads/main', 'b' * 40 + '\t' + REF,
                       (HEAD + '\t' + REF + '\n') * 2]:
            git.return_value.stdout = output
            self.assertFalse(published(self.db, *self.owner, 'P0-A', HEAD))
        git.side_effect = subprocess.TimeoutExpired('git', 20)
        self.assertFalse(published(self.db, *self.owner, 'P0-A', HEAD))
        self.assertEqual(self.db.execute('SELECT COUNT(*) FROM completed').fetchone(), (0,))

    @patch('ledger.subprocess.run')
    def test_successors(self, git):
        def repeat(i, after):
            ticket = f'P0-{i}'
            row = record(id=i, body=f'FLIGHT/1 ASSIGN {ticket} CODEX QUEUE_SELECT')
            return claim(self.db, [row], *self.owner, ticket, after)
        self.assertFalse(repeat(2, 'P0-A'))
        git.return_value.stdout = HEAD + '\t' + REF + '\n'
        self.assertTrue(published(self.db, *self.owner, 'P0-A', HEAD))
        self.assertFalse(repeat(2, None))
        self.assertTrue(repeat(2, 'P0-A'))
        self.assertFalse(published(self.db, *self.owner, 'P0-2', HEAD))
        git.return_value.stdout = 'b' * 40 + '\t' + REF
        self.assertTrue(published(self.db, *self.owner, 'P0-2', 'b' * 40))
        self.assertFalse(repeat(3, 'P0-A'))
        self.assertTrue(repeat(3, 'P0-2'))
