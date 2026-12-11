"""Read-only issue #1 decoder. No comment supplies a path, command or prompt."""
import json
import sys
import re

ISSUE = 'https://api.github.com/repos/KtotheG/Flight/issues/1'
OWNER_ID = 10766970
PACKAGES = {
    'QUEUE_SELECT': ('CODEX', 'codex/p0-flight-queue'),
    'QUEUE_CLAIM': ('CODEX', 'codex/p0-flight-queue'),
    'D8_CAPTURE': ('CHATGPT', 'chatgpt/d8-capture'),
    'D12D_CACHE': ('CODEX', 'codex/d12d-cache'),
}


def assignments(rows):
    seen = set()
    valid = (r for r in rows if isinstance(r, dict)
             and type(r.get('id')) is int and 0 < r['id'] < 2**63
             and isinstance(r.get('body'), str) and isinstance(r.get('user'), dict)
             and isinstance(r.get('created_at'), str))
    for row in sorted(valid, key=lambda item: item['id']):
        if (row.get('issue_url') != ISSUE or
                row.get('user', {}).get('id') != OWNER_ID or
                not row.get('created_at') or row['created_at'] != row.get('updated_at')):
            continue
        fields = row['body'].split(' ')
        if len(fields) != 5 or fields[:2] != ['FLIGHT/1', 'ASSIGN']:
            continue
        _, _, ticket, role, package = fields
        if (package not in PACKAGES or PACKAGES[package][0] != role or
                ticket in seen or not valid_ticket(ticket)):
            continue
        seen.add(ticket)
        yield dict(ticket=ticket, role=role, package=package,
                   branch=PACKAGES[package][1], comment=row['id'])


def valid_ticket(ticket):
    return re.fullmatch(r'[A-Z][A-Z0-9]{0,11}-[A-Z0-9]{1,12}', ticket)


if __name__ == '__main__':
    for job in assignments(json.loads(line) for line in sys.stdin):
        print(json.dumps(job, sort_keys=True))
