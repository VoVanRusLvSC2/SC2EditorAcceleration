"""Saved component projections. No references to live editor objects."""
from collections import defaultdict
from pathlib import PurePosixPath
import xml.etree.ElementTree as ET

SYMBOLS = {"Trigger", "Variable", "FunctionDef", "ParamDef", "Preset", "PresetValue", "Structure"}
TRIGGER_GROUP = frozenset(SYMBOLS)
NON_DATA = TRIGGER_GROUP | {"Asset", "UI"}


def qualified(library, ident):
    return f"lib_{library}_{ident}" if library else ident


def trigger_rows(root, name):
    """Fold private call/parameter chains into owning trigger references once per component."""
    libraries = [(root.get("Id","") if root.tag=="Library" else "",root)]
    libraries += [(item.get("Id",""),item) for item in root.iter("Library") if item is not root]
    graph = defaultdict(set)
    owners = []
    parent_of = defaultdict(list)
    for library, parent in libraries:
        for el in parent.findall("Element"):
            kind, ident = el.get("Type"), el.get("Id")
            if not kind or not ident:
                continue
            key = kind, qualified(library,ident)
            if kind=="Category":
                for item in el.findall("Item"):
                    if item.get("Type") and item.get("Id"):
                        ref=(item.get("Type"),qualified(item.get("Library",library),item.get("Id")))
                        parent_of[ref].append(key)
            if kind in SYMBOLS:
                owners.append((key,el))
            for ref in el.iter():
                if ref is not el and ref.get("Type") and ref.get("Id"):
                    graph[key].add((ref.get("Type"), qualified(ref.get("Library",library),ref.get("Id"))))
    for (kind,ident), el in owners:
        seen = {(kind,ident)}
        queue = list(graph[kind,ident])
        refs = set()
        while queue:
            target = queue.pop()
            if target in seen:
                continue
            seen.add(target)
            if target[0] in SYMBOLS:
                refs.add(target[0]+"/"+target[1])
            else:
                queue.extend(graph.get(target,()))
        values = {v for child in el.iter() for k,v in child.attrib.items() if k not in ("id","Id") and v}
        values.update(refs)
        key=kind,ident
        labels=[]
        while key and len(labels)<48:
            label=f"{key[0]}/Name/{key[1]}"
            if label in labels or len(parent_of[key])>1:
                labels=[]
                break
            labels.append(label)
            key=next(iter(parent_of[key]),None)
        yield [kind,ident,kind,name,f"{kind}/Name/{ident}","",ET.tostring(el,encoding="unicode"),
               sorted(values),list(reversed(labels)) if not key else []]


def layout_rows(root, name):
    """Keep distinct same-name siblings, templates and parent paths."""
    doc = PurePosixPath(name.replace("\\","/")).stem
    stack=[(root,(doc,),())]
    while stack:
        el, parents, ordinal = stack.pop()
        label = el.get("name") or el.get("Name") or el.get("id")
        path = parents
        if label:
            kind=el.get("type") or el.tag
            path = parents+(f"{label} [{kind}]",)
            attributes = sorted({v for v in el.attrib.values() if v})
            # Do not duplicate every descendant for every ancestor.
            node = ET.Element(el.tag,el.attrib)
            for child in el:
                if not child.get("name"):
                    ET.SubElement(node,child.tag,child.attrib)
            yield ["UI", " > ".join(path), kind, name, label, "",
                   ET.tostring(node,encoding="unicode"),attributes, ".".join(map(str,ordinal))]
        for i in range(len(el)-1,-1,-1):
            stack.append((el[i],path,ordinal+(i,)))


def property_names(el):
    return sorted({child.tag for child in el.iter() if child is not el} |
                  {key for child in el.iter() for key in child.attrib if key not in ("id","value")})
