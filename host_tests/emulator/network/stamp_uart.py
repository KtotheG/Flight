"""Timestamp trial output as received, before the harness replays the log."""
import sys
import time

for line in sys.stdin.buffer:
    if b"trial: FRAME " in line or b"trial: FETCH " in line:
        stamp = f"runner_ms={time.time_ns() // 1000000} mono_ms={time.monotonic_ns() // 1000000} "
        sys.stdout.buffer.write(stamp.encode("ascii"))
    sys.stdout.buffer.write(line)
    sys.stdout.buffer.flush()
