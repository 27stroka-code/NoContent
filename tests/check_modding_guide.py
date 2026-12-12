"""Check that the modding guide and its installable examples stay in sync."""
import json
from pathlib import Path
import re
import sys
from zipfile import ZipFile


def prose(path):
    source = path.read_text(encoding="utf-8")
    return re.sub(r"(?ms)^[ ]*(\x60{3,}|~{3,})[^\n]*\n.*?^[ ]*\1[ ]*$", "", source)


def anchors(path):
    return {
        re.sub(r"[^\w -]", "", title.lower()).replace(" ", "-")
        for title in re.findall(r"^#{1,6} (.+)$", prose(path), re.M)
    }


def check(root):
    guide = root / "docs/MODDING_GUIDE.md"
    source = guide.read_text(encoding="utf-8")
    links = re.findall(r"\]\(([^)]+)\)", prose(guide))
    for link in links:
        if "://" in link:
            continue
        name, _, anchor = link.partition("#")
        target = guide.parent / name if name else guide
        assert target.is_file(), f"Missing link target: {link}"
        assert not anchor or anchor in anchors(target), f"Missing section: {link}"

    boxes = re.findall(r"(?ms)^\x60{3}(?:json|lua)\n(.*?)^\x60{3}$", source)
    examples = guide.parent / "examples/modding"
    names = ("manifest.json", "server/prefabs.json", "client/main.lua")
    for name, box in zip(names, boxes[:3], strict=True):
        assert (examples / "lab_block" / name).read_text(encoding="utf-8") == box, name

    for mod in ("lab_block", "wall_notice", "quiet_mod"):
        with ZipFile(examples / (mod + ".zip")) as archive:
            manifest = json.loads(archive.read("manifest.json"))
            assert manifest["id"] == mod and manifest["apiVersion"] == 1, mod
            assert manifest["clientEntry"] in archive.namelist(), mod
            folder = examples / mod
            if folder.is_dir():
                expected = {
                    item.relative_to(folder).as_posix(): item.read_bytes()
                    for item in folder.rglob("*") if item.is_file()
                }
                assert set(archive.namelist()) == expected.keys(), mod
                assert all(archive.read(path) == data for path, data in expected.items()), mod

    assert len(re.findall(r"^(?:~~~|\x60{3})mermaid$", source, re.M)) == 8
    print(f"{root}: {len(links)} links, 8 graphs, lab_block source and 3 archives checked")


if __name__ == "__main__":
    roots = [Path(name) for name in sys.argv[1:]] or [Path(__file__).resolve().parents[1]]
    for installation in roots:
        check(installation)


