#!/usr/bin/env python3
"""Checks no linter here has: JSON that parses, the .uplugin's fields, stray whitespace, and Markdown links to files that exist. The same file is in every mod's repo."""
import json
import re
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
names = subprocess.run(["git", "-C", root, "ls-files", "-z", "--cached", "--others", "--exclude-standard"], capture_output=True, text=True, check=True).stdout.split("\0")
files = [root / name for name in names if name and (root / name).is_file()]
problems = []


def is_live(name):
    """Not the notes and test plugins of research/ and design/, which are kept as they were."""
    return name.parts[0] not in ("research", "design")



for path in files:
    name = path.relative_to(root)
    if path.suffix in (".json", ".uplugin"):
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
        except ValueError as error:  # Unreal skips a plugin whose .uplugin does not parse
            problems.append(f"{name}: {error}")
            continue
        if path.suffix == ".uplugin" and path.parent.parent == root:  # the mod itself, not a test plugin in research/
            problems += [f"{name}: no {field}" for field in ("SemVersion", "GameVersion", "SupportURL", "DocsURL") if not data.get(field)]
            if data.get("VersionName") != data.get("SemVersion"):
                problems.append(f"{name}: VersionName {data.get('VersionName')} is not SemVersion {data.get('SemVersion')}")
    elif path.suffix in (".cpp", ".h", ".inl", ".cs", ".py", ".mjs", ".sh") and is_live(name):
        for number, line in enumerate(path.read_text(encoding="utf-8-sig").split("\n"), 1):
            if line != line.rstrip() or "\t" in line:
                problems.append(f"{name}:{number}: a tab, or space at the end of the line")
    elif path.suffix == ".md":
        text = path.read_text(encoding="utf-8")
        text = re.sub(r"^```.*?^```|`[^`\n]*`", "", text, flags=re.M | re.S)
        for target in re.findall(r'\]\(<?([^)\s>]+)|(?:src|href)="([^"]+)"', text):
            link = "".join(target).split("#")[0]
            if not link or re.match(r"[a-z]+:|\.\./\.\./(issues|releases|wiki)", link):
                continue
            here = path.parent / link
            if not here.exists() and not here.with_name(here.name + ".md").exists():  # wiki pages link without the .md
                problems.append(f"{name}: broken link {link}")
        # A link around a picture alone is read out by the picture's alt text, so that can't be empty.
        for inside in re.findall(r"<a [^>]*>(.*?)</a>", text, flags=re.S):
            if not re.sub(r"<[^>]*>", "", inside).strip() and not re.search(r'alt="[^"]+"', inside):
                problems.append(f"{name}: a link with no text or alt text: {inside.strip()}")

print("\n".join(problems) or f"{len(files)} files")
sys.exit(bool(problems))
