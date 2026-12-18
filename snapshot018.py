"""Read-only, map-local snapshot for CPU replay. Never infer a complete mod graph."""
from collections import OrderedDict, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import sqlite3
import time
import xml.etree.ElementTree as ET

import archive
from catalog_launch import SUPPORTED


def key(source, language, dependencies, view, editor=SUPPORTED):
    context = [2, editor, source, language, list(dependencies), view]
    return sha256(json.dumps(context, ensure_ascii=False, sort_keys=True).encode()).hexdigest()


class Cache:
    """Bound serialized values across window, map and persistent replay scopes."""
    def __init__(self, path, ram=512 << 20, disk=2 << 30):
        self.ram, self.disk = ram, disk
        self.memory = OrderedDict()
        self.cost = 0
        self.db = sqlite3.connect(path)
        self.db.execute("CREATE TABLE IF NOT EXISTS derived(k TEXT PRIMARY KEY,t INTEGER,h TEXT,v BLOB)")
        self.db.execute("CREATE INDEX IF NOT EXISTS recent ON derived(t)")

    def close(self):
        self.db.close()

    def remember(self, k, value):
        self.cost -= len(self.memory.pop(k, b""))
        if len(value) > self.ram:
            return
        while self.cost + len(value) > self.ram:
            self.cost -= len(self.memory.popitem(last=False)[1])
        self.memory[k] = value
        self.cost += len(value)

    def get(self, k):
        if k in self.memory:
            self.memory.move_to_end(k)
            return self.memory[k]
        with self.db:
            row = self.db.execute("SELECT h,v FROM derived WHERE k=? AND length(v)<=?", (k, self.disk)).fetchone()
            if row:
                h, data = row
                if sha256(k.encode()+data).hexdigest() == h:
                    self.db.execute("UPDATE derived SET t=? WHERE k=?", (time.time_ns(), k))
                    self.remember(k, data)
                    return data
                self.db.execute("DELETE FROM derived WHERE k=?", (k,))
        return None

    def put(self, k, value, persistent=True):
        self.remember(k, value)
        if not persistent or len(value) > self.disk:
            return
        with self.db:
            self.db.execute("DELETE FROM derived WHERE k=?", (k,))
            size = self.db.execute("SELECT coalesce(sum(length(v)),0) FROM derived").fetchone()[0]
            while size + len(value) > self.disk:
                old, cost = self.db.execute("SELECT k,length(v) FROM derived ORDER BY t,k LIMIT 1").fetchone()
                self.db.execute("DELETE FROM derived WHERE k=?", (old,))
                size -= cost
            self.db.execute("INSERT INTO derived VALUES(?,?,?,?)",
                            (k, time.time_ns(), sha256(k.encode()+value).hexdigest(), value))


def parse(files, language):
    # A local label or a literal ID is a replay key only. External references
    # stay unresolved. Keep duplicates and original XML order, including libraries.
    labels = {}
    objects = []
    for path, data in files:
        if path.lower().startswith(language.lower()+".sc2data\\localizeddata\\"):
            for line in data.decode("utf-8-sig").splitlines():
                k, sep, v = line.partition("=")
                if sep:
                    labels[k] = v
    for path, data in files:
        low = path.lower()
        if low != "triggers" and not low.endswith((".xml", ".sc2layout")):
            continue
        if b"<!DOCTYPE" in data.upper():
            raise ValueError("unexpected document type")
        root = ET.fromstring(data)
        if low == "triggers":
            for lib in [root, *root.iter("Library")]:
                scope = lib.get("Id", "")
                for e in lib.findall("Element"):
                    kind, ident = e.get("Type", ""), e.get("Id", "")
                    name = labels.get(f"{kind}/Name/{ident}", e.findtext("Identifier") or ident)
                    refs = [(x.get("Library", scope), x.get("Type"), x.get("Id"))
                            for x in e.iter() if x is not e and x.get("Type") and x.get("Id")]
                    objects.append(((scope, kind, ident), name, None, refs))
        elif root.tag == "Catalog":
            for e in root:
                ident = e.get("id")
                if not ident:
                    continue
                parent = ("data", e.tag, e.get("parent")) if e.get("parent") else None
                name = labels.get(f"{e.tag.removeprefix('C')}/Name/{ident}", ident)
                objects.append((("data", e.tag, ident), name, parent, []))
        elif low.endswith(".sc2layout"):
            def visit(e, parent=None):
                current = (path, e.tag, e.get("name", ""))
                refs = [(path, e.tag, e.get("template"))] if e.get("template") else []
                objects.append((current, current[2], parent, refs))
                for child in e:
                    visit(child, current)
            visit(root)

    ids, by_key = {}, defaultdict(list)
    for i, (k, *_) in enumerate(objects):
        by_key[k].append(i)
        ids.setdefault(k, len(ids))
    rows = []
    missing = 0
    for i, (k, label, parent, refs) in enumerate(objects):
        targets = []
        for ref in refs:
            if len(by_key[ref]) == 1:
                targets.append(by_key[ref][0])
            else:
                missing += 1
        p = ""
        if parent:
            if len(by_key[parent]) == 1 and by_key[parent][0] != i:
                p = by_key[parent][0]
            else:
                missing += 1
        # Escape embedded control characters, preserving literal backslashes.
        rows.append([ids[k], k[1], json.dumps(label, ensure_ascii=False)[1:-1], p, *targets])
    return dict(rows=rows, unresolved=missing, edges=sum(len(row)-4 for row in rows), complete=False)


def extract(path, cache, out, language="enUS"):
    files = []
    with archive.opened(path.resolve()) as handle:
        names = archive.read_open(handle, "(listfile)").decode("utf-8-sig").splitlines()
        for name in names:
            low = name.lower()
            if (low == "triggers" or low.endswith((".sc2layout",
                    "triggerstrings.txt", "gamestrings.txt")) or
                    ("\\gamedata\\" in low and low.endswith(".xml"))):
                files.append((name, archive.read_open(handle, name)))
    keys = [(name, sha256(data).hexdigest()) for name, data in files]
    # Only the map-local domain. No implicit dependency on the installed CASC data.
    k = key(keys, language, [], "map-local-v1")
    blob = cache.get(k)
    hit = blob is not None
    if not hit:
        blob = json.dumps(parse(files, language), ensure_ascii=False).encode()
        cache.put(k, blob)
    result = json.loads(blob)
    if not result["rows"]:
        raise ValueError("empty fixture")
    with out.open("w", encoding="utf-8", newline="\n") as f:
        for row in result["rows"]:
            if any("\t" in str(x) or "\n" in str(x) or "\r" in str(x) for x in row):
                raise ValueError("bad snapshot")
            print(*row, sep="\t", file=f)
    return dict(name=path.stem, hit=hit, key=k, rows=len(result["rows"]), edges=result["edges"],
                unresolved=result["unresolved"], complete=False)
