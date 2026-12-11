"""Bounded, all-or-nothing JSONL comment intake; no dispatch or writes."""
import json

MAX_LINE = 256 * 1024
MAX_TOTAL = 8 * 1024 * 1024

def _pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate JSON key")
        result[key] = value
    return result

def _constant(value):
    raise ValueError("nonstandard JSON constant")

def decode(stream, *, pagination_complete=False):
    """Read a binary stream with bounded readline; return only complete input.

    Caller must independently establish pagination completeness.
    """
    if pagination_complete is not True:
        raise ValueError("pagination not confirmed complete")
    rows, ids, total = [], set(), 0
    while True:
        line = stream.readline(min(MAX_LINE, MAX_TOTAL - total) + 1)
        if not isinstance(line, bytes):
            raise ValueError("binary stream required")
        if not line:
            break
        total += len(line)
        if len(line) > MAX_LINE or total > MAX_TOTAL:
            raise ValueError("input exceeds byte limit")
        try:
            row = json.loads(line.decode("utf-8"), object_pairs_hook=_pairs,
                             parse_constant=_constant)
        except (ValueError, RecursionError) as exc:
            raise ValueError("invalid JSONL record") from exc
        if not isinstance(row, dict):
            raise ValueError("record must be object")
        ident = row.get("id")
        if type(ident) is not int or ident <= 0 or ident in ids:
            raise ValueError("invalid or duplicate comment id")
        user = row.get("user")
        if (not isinstance(user, dict) or type(user.get("id")) is not int
                or user["id"] <= 0
                or any(not isinstance(row.get(k), str) for k in
                       ("issue_url", "created_at", "updated_at", "body"))):
            raise ValueError("invalid comment fields")
        ids.add(ident)
        rows.append(row)
    return rows
