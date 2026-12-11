"""Independent process contention and crash-boundary tests for the queue ledger."""
import multiprocessing as mp
import os
import sqlite3
import tempfile
import unittest

from ledger import claim, complete
from selector import ISSUE, OWNER_ID

BRANCH = 'codex/p0-flight-queue'


def event(ticket='P0-A', package='QUEUE_SELECT', ident=1):
    return dict(id=ident, issue_url=ISSUE, user={'id': OWNER_ID},
                created_at='2026-12-11T00:00:00Z',
                updated_at='2026-12-11T00:00:00Z',
                body=f'FLIGHT/1 ASSIGN {ticket} CODEX {package}')


def worker(path, row, ticket, gate, results, operation):
    try:
        with sqlite3.connect(path, timeout=15) as db:
            gate.wait(timeout=30)
            if operation == 'complete':
                job = row if complete(db, 'CODEX', BRANCH, ticket, row) else None
            else:
                job = claim(db, [row], 'CODEX', BRANCH, ticket)
        results.put(('ok', job))
    except Exception as exc:
        results.put(('error', repr(exc)))


class CrashAfterInsert(sqlite3.Connection):
    """Interrupt the actual claim INSERT, before its context can commit."""

    def execute(self, sql, parameters=()):
        cursor = super().execute(sql, parameters)
        if sql.lstrip().upper().startswith('INSERT OR IGNORE INTO CLAIMS'):
            os._exit(73 if cursor.rowcount == 1 and self.in_transaction else 74)
        return cursor


def crash_worker(path, committed):
    db = sqlite3.connect(path, factory=sqlite3.Connection if committed
                         else CrashAfterInsert)
    if committed:
        job = claim(db, [event()], 'CODEX', BRANCH, 'P0-A')
        os._exit(71 if job else 72)
    claim(db, [event()], 'CODEX', BRANCH, 'P0-A')
    os._exit(75)  # The expected interruption was not reached.


class Contention(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = os.path.join(self.tmp.name, 'claims.db')
        self.ctx = mp.get_context('spawn')

    def rows(self):
        with sqlite3.connect(self.path) as db:
            return db.execute('SELECT ticket, comment, package FROM claims').fetchall()

    def race(self, jobs, operation='claim'):
        gate = self.ctx.Barrier(len(jobs) + 1)
        results = self.ctx.Queue()
        processes = [self.ctx.Process(target=worker,
                     args=(self.path, row, ticket, gate, results, operation))
                     for row, ticket in jobs]
        try:
            for process in processes:
                process.start()
            gate.wait(timeout=30)
            replies = [results.get(timeout=30) for _ in processes]
            for process in processes:
                process.join(10)
                self.assertEqual(process.exitcode, 0)
            self.assertTrue(all(status == 'ok' for status, _ in replies), replies)
            return [job for _, job in replies if job is not None]
        finally:
            for process in processes:
                if process.pid is not None:
                    if process.is_alive():
                        process.terminate()
                    process.join(5)
                    process.close()
            results.close()
            results.join_thread()

    def test_same_ticket_cold_database(self):
        winners = self.race([(event(), 'P0-A')] * 8)
        self.assertEqual(len(winners), 1)
        self.assertEqual(self.rows(), [('P0-A', 1, 'QUEUE_SELECT')])

    def test_distinct_tickets_same_package(self):
        jobs = [(event(f'P0-{i}', ident=i+1), f'P0-{i}') for i in range(8)]
        winners = self.race(jobs)
        self.assertEqual(len(winners), 1)
        job = winners[0]
        self.assertEqual(self.rows(), [(job['ticket'], job['comment'], job['package'])])
        with sqlite3.connect(self.path) as db:
            self.assertTrue(complete(db, 'CODEX', BRANCH, job['ticket'], 'a' * 40))
        with sqlite3.connect(self.path) as db:
            self.assertIsNone(claim(db, [event('P0-Z', ident=99)],
                                    'CODEX', BRANCH, 'P0-Z'))
            self.assertIsNotNone(claim(db, [event('P0-Y', 'QUEUE_CLAIM', 100)],
                                       'CODEX', BRANCH, 'P0-Y'))

    def run_crash(self, committed, expected):
        process = self.ctx.Process(target=crash_worker, args=(self.path, committed))
        process.start()
        try:
            process.join(20)
            self.assertEqual(process.exitcode, expected)
        finally:
            if process.is_alive():
                process.terminate()
            process.join(5)
            process.close()

    def test_crash_after_commit_preserves_reservation(self):
        self.run_crash(True, 71)
        with sqlite3.connect(self.path) as db:
            self.assertIsNone(claim(db, [event()], 'CODEX', BRANCH, 'P0-A'))
        self.assertEqual(self.rows(), [('P0-A', 1, 'QUEUE_SELECT')])

    def test_crash_before_commit_rolls_back(self):
        with sqlite3.connect(self.path) as db:
            from ledger import prepare
            prepare(db)
        self.run_crash(False, 73)
        self.assertEqual(self.rows(), [])
        with sqlite3.connect(self.path) as db:
            self.assertIsNotNone(claim(db, [event()], 'CODEX', BRANCH, 'P0-A'))
        self.assertEqual(self.rows(), [('P0-A', 1, 'QUEUE_SELECT')])

    def test_distinct_packages_same_branch_exclusive(self):
        winners = self.race([(event(), 'P0-A'),
                             (event('P0-B', 'QUEUE_CLAIM', 2), 'P0-B')])
        self.assertEqual(len(winners), 1)

    def test_competing_completions(self):
        with sqlite3.connect(self.path) as db:
            self.assertIsNotNone(claim(db, [event()], 'CODEX', BRANCH, 'P0-A'))
            self.assertFalse(complete(db, 'CHATGPT', BRANCH, 'P0-A', 'a' * 40))
            self.assertFalse(complete(db, 'CODEX', 'wrong-branch', 'P0-A', 'a' * 40))
        shas = [format(i + 1, '040x') for i in range(8)]
        winners = self.race([(sha, 'P0-A') for sha in shas], 'complete')
        self.assertEqual(len(winners), 1)
        with sqlite3.connect(self.path) as db:
            self.assertEqual(db.execute('SELECT ticket, sha FROM completed').fetchall(),
                             [('P0-A', winners[0])])
            self.assertFalse(complete(db, 'CODEX', BRANCH, 'P0-A', 'f' * 40))
            self.assertIsNotNone(claim(db, [event('P0-B', 'QUEUE_CLAIM', 2)],
                                       'CODEX', BRANCH, 'P0-B'))
            self.assertIsNone(claim(db, [event()], 'CODEX', BRANCH, 'P0-A'))


if __name__ == '__main__':
    unittest.main()
