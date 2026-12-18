"""Bound the lifetime of pending component references while preserving override order."""
from collections import deque


def ordered_components(pool, parse, components, limit, cancelled=None):
    if limit <= 0 or len(components) <= limit:
        yield from pool.map(parse, components)
        return
    pending = deque()
    try:
        for name in components:
            if len(pending) >= limit:
                yield pending.popleft().result()
            if cancelled and cancelled():
                raise InterruptedError("Superseded component batch")
            pending.append(pool.submit(parse, name))
        while pending:
            yield pending.popleft().result()
    finally:
        for future in pending:
            future.cancel()
