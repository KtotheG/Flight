from hashlib import sha256
import subprocess
import unittest
from unittest.mock import patch

import recovery as r


class Recovery(unittest.TestCase):
    def setUp(self):
        self.job = r.Assignment(11, sha256(b'fixture').hexdigest(), 'example',
                                'a' * 40, ('one.py',))
        self.tip = 'b' * 40
        self.event = dict(id=11, issue_url=r.ISSUE, user=dict(id=r.OWNER_ID),
                          created_at='t', updated_at='t', body='fixture')
        self.diff = dict(status='ahead', total_commits=1,
                         commits=[dict(sha=self.tip, parents=[dict(sha=self.job.base)])],
                         files=[dict(filename=r.PREFIX + 'one.py', status='added')])
        def response(path):
            return self.event if path.startswith('/issues/') else self.diff
        self.enterContext(patch.object(r, 'api', side_effect=response))
        self.head = self.enterContext(patch.object(r, 'head', return_value=self.tip))

    def test_cold_recovery(self):
        for tip, state in [(self.tip, 'PUBLISHED_REVIEW_REQUIRED'), (None, 'NO_REF'),
                           (self.job.base, 'BASE_ONLY')]:
            self.head.return_value = tip
            for _ in range(2):
                self.assertEqual(r.recover(self.job), dict(head=tip, state=state))

    def test_edited_source(self):
        for key, value in [('user', {'id': 3}), ('body', 'changed'), ('id', 12),
                           ('updated_at', 'later'), ('issue_url', r.ISSUE + '0')]:
            with patch.dict(self.event, {key: value}), self.assertRaises(ValueError):
                r.recover(self.job)
        self.head.assert_not_called()

    def test_divergence(self):
        for key, value in [('total_commits', 2), ('files', []), ('status', 'behind'),
                           ('commits', [dict(sha=self.tip, parents=[])]),
                           ('files', [dict(filename='other', status='added')])]:
            with patch.dict(self.diff, {key: value}), self.assertRaises(ValueError):
                r.recover(self.job)

    def test_racing_publish(self):
        self.head.side_effect = [None, self.tip]
        with self.assertRaises(ValueError):
            r.recover(self.job)

    def test_failed_lookup_never_becomes_missing(self):
        with patch.object(r, 'check', side_effect=subprocess.TimeoutExpired('gh', 30)):
            self.assertTrue(all(v['state'] == 'HOLD' for v in r.audit().values()))
