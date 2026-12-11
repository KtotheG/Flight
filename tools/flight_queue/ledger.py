"""Single-executor persistent reservation. A claim never starts a shell."""
import argparse
import json
import sqlite3
import sys
import re
import subprocess

from selector import PACKAGES, assignments


def prepare(db):
    db.execute('BEGIN IMMEDIATE')
    db.execute("""CREATE TABLE IF NOT EXISTS claims (
               ticket TEXT PRIMARY KEY, comment INTEGER UNIQUE NOT NULL,
               package TEXT UNIQUE NOT NULL, payload TEXT NOT NULL)""")
    db.execute("""CREATE TABLE IF NOT EXISTS completed (
               ticket TEXT PRIMARY KEY, sha TEXT NOT NULL)""")


def complete(db, role, branch, ticket, sha):
    """Record a locally verified handoff. Does not authorize a merge."""
    if not re.fullmatch('[0-9a-f]{40}', sha):
        return False
    with db:
        prepare(db)
        row = db.execute('SELECT payload FROM claims WHERE ticket=?', (ticket,)).fetchone()
        if not row:
            return False
        job = json.loads(row[0])
        if (job['role'], job['branch']) != (role, branch):
            return False
        if sha == job.get('previous_sha'):
            return False
        return db.execute('INSERT OR IGNORE INTO completed VALUES (?, ?)',
                          (ticket, sha)).rowcount == 1


def published(db, role, branch, ticket, sha):
    """Fail closed unless the requested exact head is on the assigned Flight ref."""
    if (role, branch) not in PACKAGES.values() or not re.fullmatch('[0-9a-f]{40}', sha):
        return False
    ref = 'refs/heads/' + branch
    try:
        result = subprocess.run(
            ['git', 'ls-remote', '--exit-code', '--refs',
             'https://github.com/KtotheG/Flight.git', ref],
            capture_output=True, text=True, timeout=20, check=True)
    except (OSError, subprocess.SubprocessError):
        return False
    if result.stdout.splitlines() != [sha + '\t' + ref]:
        return False
    return complete(db, role, branch, ticket, sha)


def claim(db, events, role, branch, ticket, after=None):
    job = next((item for item in assignments(events) if item['ticket'] == ticket), None)
    if not job or job['role'] != role or job['branch'] != branch:
        return None
    with db:
        prepare(db)
        active = db.execute("""SELECT payload FROM claims LEFT JOIN completed USING(ticket)
                               WHERE completed.ticket IS NULL""")
        if any(json.loads(row[0])['branch'] == branch for row in active):
            return None
        key = job['package']
        if after is not None:
            previous = db.execute("""SELECT payload, sha FROM claims JOIN completed USING(ticket)
                                      WHERE claims.ticket=?""", (after,)).fetchone()
            if not previous:
                return None
            prior = json.loads(previous[0])
            if (prior['package'] != key or prior['branch'] != branch or
                    prior['role'] != role or prior['comment'] >= job['comment']):
                return None
            # One child per completed ticket, even on pre-existing UNIQUE schemas.
            key += '@' + after
            job.update(after=after, previous_sha=previous[1])
        result = db.execute('INSERT OR IGNORE INTO claims VALUES (?, ?, ?, ?)',
                            (ticket, job['comment'], key, json.dumps(job)))
        if result.rowcount == 1:
            return job
    return None


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('database')
    parser.add_argument('role', choices=['CHATGPT', 'CODEX'])
    parser.add_argument('branch')
    parser.add_argument('ticket')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--after', metavar='COMPLETED_TICKET')
    mode.add_argument('--complete', metavar='VERIFIED_SHA')
    args = parser.parse_args()
    with sqlite3.connect(args.database) as connection:
        if args.complete is not None:
            if not published(connection, args.role, args.branch, args.ticket, args.complete):
                sys.exit('Completion refused: check claim, network and published branch head')
            sys.exit(0)
        job = claim(connection, (json.loads(line) for line in sys.stdin),
                    args.role, args.branch, args.ticket, args.after)
        if not job:
            sys.exit('No eligible unclaimed assignment')
        print(json.dumps(job, sort_keys=True))
