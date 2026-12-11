"""Single-executor persistent reservation. A claim never starts a shell."""
import argparse
import json
import sqlite3
import sys

from selector import assignments


def claim(db, events, role, branch, ticket):
    job = next((item for item in assignments(events) if item['ticket'] == ticket), None)
    if not job or job['role'] != role or job['branch'] != branch:
        return None
    with db:
        db.execute('''CREATE TABLE IF NOT EXISTS claims (
                   ticket TEXT PRIMARY KEY, comment INTEGER UNIQUE NOT NULL,
                   package TEXT UNIQUE NOT NULL, payload TEXT NOT NULL)''')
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
    args = parser.parse_args()
    with sqlite3.connect(args.database) as connection:
        job = claim(connection, (json.loads(line) for line in sys.stdin),
                    args.role, args.branch, args.ticket)
        if not job:
            sys.exit('No eligible unclaimed assignment')
        print(json.dumps(job, sort_keys=True))
