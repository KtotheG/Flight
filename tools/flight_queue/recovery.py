"""Read-only recovery audit for reviewed Flight handoffs. Never dispatch work."""
from dataclasses import dataclass
from hashlib import sha256
import json
import re
import subprocess

from selector import ISSUE, OWNER_ID

REPO = 'KtotheG/Flight'
ROOT = 'repos/' + REPO
URL = 'https://github.com/' + REPO + '.git'
PREFIX = 'tools/flight_queue/'


@dataclass(frozen=True)
class Assignment:
    comment: int
    digest: str
    branch: str
    base: str
    paths: tuple
    operation: str = 'added'


# This reviewed registry, not remote comment text, defines the allowed changes.
JOBS = {
    'P0-G': Assignment(7634834706,
        'e9f5fd6d7577283c73ab7afa18e17b271373eb2a8c8b09c1c3db2cc3d3976a9a',
        'chatgpt/p0-negative', 'a29bc1b21f0d793f62957f33d1f61b1794dac573',
        ('test_replay.py',)),
    'P0-H': Assignment(7634894942,
        'fd786cdd4e408e8046c5bb9569641aee1426ec202c8403c9c8d42626b04e8681',
        'chatgpt/p0-bound-intake', '97b9bd805fc703c48c4025bcd9f4a1057a69ec10',
        ('intake.py', 'test_intake.py')),
    'P0-I': Assignment(7634972443,
        '27c845af365ad45d939405025783a2982c44e5bac87f15858106ef4c22e53c80',
        'chatgpt/p0-queue-recheck', '841f227fdcc888e9b659d346d50c020a9aa28865',
        ('test_contention.py',), 'modified'),
}


def api(path):
    return json.loads(subprocess.check_output(
        ['gh', 'api', '--hostname', 'github.com', ROOT + path], timeout=30))


def head(branch):
    ref = 'refs/heads/' + branch
    result = subprocess.run(['git', 'ls-remote', '--exit-code', '--refs', URL, ref],
                            capture_output=True, text=True, timeout=30)
    if result.returncode == 2 and not result.stdout:
        return None
    if result.returncode or not re.fullmatch('[0-9a-f]{40}\t' + re.escape(ref) + '\n',
                                             result.stdout):
        raise ValueError('unverified remote')
    return result.stdout[:40]


def check(job):
    row = api('/issues/comments/' + str(job.comment))
    if (row['id'] != job.comment or row['issue_url'] != ISSUE or
            row['user']['id'] != OWNER_ID or not row['created_at'] or
            row['created_at'] != row['updated_at'] or
            sha256(row['body'].encode()).hexdigest() != job.digest):
        raise ValueError('assignment mismatch')
    return row['updated_at']


def recover(job):
    stamp = check(job)
    tip = head(job.branch)
    state = 'NO_REF' if tip is None else 'BASE_ONLY'
    if tip and tip != job.base:
        diff = api('/compare/' + job.base + '...' + tip)
        commits = diff['commits']
        files = diff['files']
        if (diff['status'] != 'ahead' or diff['total_commits'] != 1 or
                len(commits) != 1 or commits[0]['sha'] != tip or
                [p['sha'] for p in commits[0]['parents']] != [job.base] or
                len(files) != len(job.paths) or
                {f['filename'] for f in files} != {PREFIX + p for p in job.paths} or
                any(f['status'] != job.operation for f in files)):
            raise ValueError('unexpected history or scope')
        state = 'PUBLISHED_REVIEW_REQUIRED'
    if head(job.branch) != tip or check(job) != stamp:
        raise ValueError('changed during inspection')
    return {'state': state, 'head': tip}


def audit():
    report = {}
    for name, job in JOBS.items():
        try:
            report[name] = recover(job)
        except (OSError, subprocess.SubprocessError, ValueError, KeyError,
                IndexError, TypeError, AttributeError) as exc:
            report[name] = {'state': 'HOLD', 'cause': type(exc).__name__}
    return report


if __name__ == '__main__':
    result = audit()
    print(json.dumps(result, sort_keys=True))
    raise SystemExit(int(any(item['state'] == 'HOLD' for item in result.values())))
