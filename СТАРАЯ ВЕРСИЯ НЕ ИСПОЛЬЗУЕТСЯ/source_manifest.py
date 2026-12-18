"""A short-lived directory snapshot for an individual saved-index build."""
import hashlib
import stat


def scan(source, locale, kind, budget, cancelled=None):
    """Match the v5 index key. Preserve enumeration order for archive semantics.

    Retain small XML/text payloads already read for SHA-256 until the parse
    stage. No directory stamps are trusted across builds or for publication.
    """
    digest = hashlib.sha256(f"v5-index-3|{source}|{locale}".encode())
    names, blobs = [], {}
    files = []
    for path in source.rglob("*"):
        if cancelled and cancelled():
            raise InterruptedError("Directory scan superseded")
        try:
            info = path.stat()
        except FileNotFoundError:
            continue  # Match Path.is_file on dangling directory entries.
        if not stat.S_ISREG(info.st_mode):
            continue
        name = path.relative_to(source).as_posix()
        names.append(name)
        category = kind(name, locale)
        if category or path.name.lower() == "t3heightmap":
            files.append((path, name, category, info.st_size, info.st_mtime_ns))

    for path, name, category, size, mtime in sorted(files, key=lambda x:x[0]):
        if cancelled and cancelled():
            raise InterruptedError("Directory scan superseded")
        digest.update(repr((str(path),size,mtime)).encode())
        if category in ("text","catalog","trigger","doc","layout"):
            payload = path.read_bytes()
            digest.update(hashlib.sha256(payload).digest())
            charge = 128+len(payload)
            if charge <= budget:
                blobs[name] = payload
                budget -= charge
    return digest.hexdigest(), names, blobs
