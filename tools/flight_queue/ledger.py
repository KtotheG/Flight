"""Single-executor persistent reservation. A claim never starts a shell."""
import argparse
import json
import sqlite3
import sys
import re

from selector import assignments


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
        return db.execute('INSERT OR IGNORE INTO completed VALUES (?, ?)',
                          (ticket, sha)).rowcount == 1


def claim(db, events, role, branch, ticket):
    job = next((item for item in assignments(events) if item['ticket'] == ticket), None)
    if not job or job['role'] != role or job['branch'] != branch:
        return None
    with db:
        prepare(db)
        active = db.execute("""SELECT payload FROM claims LEFT JOIN completed USING(ticket)
                               WHERE completed.ticket IS NULL""")
        if any(json.loads(row[0])['branch'] == branch for row in active):
            return None
        result = db.execute('INSERT OR IGNORE INTO claims VALUES (?, ?, ?, ?)',
                            (ticket, job['comment'], job['package'], json.dumps(job)))
        if result.rowcount == 1:
            return job
    return None


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('database')
    parser.add_argument('role', choices=['CHATGPT', 'CODEX'])
    parser.add_argument('branch')
    parser.add_argument('ticket')
    parser.add_argument('--complete', metavar='VERIFIED_SHA')
    args = parser.parse_args()
    with sqlite3.connect(args.database) as connection:
        if args.complete is not None:
            if not complete(connection, args.role, args.branch, args.ticket, args.complete):
                sys.exit('No matching active claim or invalid SHA')
            sys.exit(0)
        job = claim(connection, (json.loads(line) for line in sys.stdin),
                    args.role, args.branch, args.ticket)
        if not job:
            sys.exit('No eligible unclaimed assignment')
        print(json.dumps(job, sort_keys=True))
