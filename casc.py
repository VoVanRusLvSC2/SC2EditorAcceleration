"""Prepare the installed CASC catalogs named directly by a saved document."""
import base64
import hashlib
import json
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from core import CACHE, GAME, KIT, read
import xml.etree.ElementTree as ET


def catalog_root(cache=CACHE, locale="ruRU"):
    info = GAME/".build.info"
    if not info.is_file():
        return None
    build = hashlib.sha256(info.read_bytes()).hexdigest()
    return Path(cache)/"casc"/(build+"-"+locale.lower())


def relative_mod(value):
    match = re.search(r"(?:^|,)file:([^,]+)",value,re.I)
    if not match:
        return None
    name = match[1].replace("\\","/").lower()
    if not re.fullmatch(r"(?:mods|campaigns)/(?:[\w .()-]+/)*[\w .()-]+\.sc2(?:mod|campaign)",name,re.I):
        return None
    if ".." in name.split("/"):
        return None
    return name


def prepare(path, locale="ruRU", cache=CACHE):
    base = catalog_root(cache,locale)
    if base is None:
        raise ValueError("Отсутствует .build.info установки StarCraft II")
    doc = ET.fromstring(read(path,"DocumentInfo"))
    mods = list(dict.fromkeys(filter(None,(relative_mod(el.text or "") for el in doc.findall("./Dependencies/Value")))))
    missing = [mod for mod in mods if not (base/mod/".ready").exists()]
    if not missing:
        return 0
    exe = KIT/"native/bin/windows-x64/sc2-mcp-casc.exe"
    count = 0
    with subprocess.Popen([exe,GAME],stdin=subprocess.PIPE,stdout=subprocess.PIPE,encoding="utf8",
                          creationflags=subprocess.CREATE_NO_WINDOW|subprocess.BELOW_NORMAL_PRIORITY_CLASS) as proc:
        def request(*args):
            proc.stdin.write("\t".join(["1",*map(str,args)])+"\n")
            proc.stdin.flush()
            response = json.loads(proc.stdout.readline())
            if "error" in response:
                raise ValueError(response["error"])
            return response["result"]

        try:
            request("info")
            for mod in missing:
                target = base/mod
                target.parent.mkdir(parents=True,exist_ok=True)
                stage = Path(tempfile.mkdtemp(dir=target.parent))
                try:
                    prefix = mod+"/"
                    files = []
                    for subdir,query in [("base.sc2data/gamedata/",""),("enus.sc2data/localizeddata/","gamestrings.txt"),
                                         (locale.lower()+".sc2data/localizeddata/","gamestrings.txt")]:
                        offset = 0
                        while offset is not None:
                            page = request("list",prefix+subdir,query,offset,100)
                            files.extend(page["items"])
                            offset = page.get("nextOffset")
                    entries = {item["path"]:item for item in files if item["local"] and item["size"]<=16*1024*1024}
                    for entry, item in entries.items():
                        relative = entry.removeprefix(prefix)
                        if relative==entry or not re.fullmatch(r"[\w./ -]+",relative) or ".." in relative.split("/"):
                            continue
                        if not relative.endswith(("data.xml","gamestrings.txt")):
                            continue
                        content = request("read",entry,0,item["size"])
                        if content["contentKey"]!=item["contentKey"]:
                            raise ValueError("CASC изменился во время подготовки")
                        file = stage/relative
                        file.parent.mkdir(parents=True,exist_ok=True)
                        file.write_bytes(base64.b64decode(content["base64"], validate=True))
                    if not any(stage.rglob("*.xml")):
                        continue
                    (stage/".ready").write_text(mod,encoding="utf8")
                    try:
                        stage.rename(target)
                    except OSError:
                        if not (target/".ready").is_file():
                            raise
                    count+=1
                finally:
                    if stage.exists():
                        shutil.rmtree(stage)
        finally:
            proc.stdin.close()
    return count
