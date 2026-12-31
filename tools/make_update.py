#!/usr/bin/env python3
"""Makes update.txt, the file boards read to find an update (src/net/update.cpp).

Usage: make_update.py firmware.bin update.txt [tag [notes.md]]
The version comes from src/version.h, the list of changes from whats-new.txt.
With a tag, it must be "v" + the version. notes.md gets the text for the
releases page.

A line in whats-new.txt can end with a wiki page, like [[Tools]] or
[[Updating#Error codes]]. The releases page links to it, boards don't show it.
"""
import hashlib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
MAX_SIZE = 0x640000    # an app slot in default_16MB.csv
MAX_TEXT = 2047        # what a board reads

firmware = pathlib.Path(sys.argv[1]).read_bytes()
found = re.search(r'APP_VERSION\s+"(\d\d\.\d\d\.\d\d)"', (ROOT / "src/version.h").read_text())
if not found:
    sys.exit("No version like 01.27.00 in src/version.h")
version = found.group(1)
if len(sys.argv) > 3 and sys.argv[3] != "v" + version:
    sys.exit(f"The tag is {sys.argv[3]}, but src/version.h says {version}")
if firmware[:1] != b"\xe9" or len(firmware) > MAX_SIZE:
    sys.exit("That is not a firmware file, or it is too big")
if version.encode() not in firmware:
    sys.exit(f"This firmware was not built from version {version}")

WIKI = "https://github.com/cj2tech/signetboard-tcg-life-counter/wiki"
KINDS = ["Added", "Changed", "Removed", "Fixed"]


def wiki_link(target):
    """[[Page#Heading]] as a link, if docs/Wiki has it."""
    page, _, heading = target.partition("#")
    file = ROOT / "docs/Wiki" / (page.replace(" ", "-") + ".md")
    if not file.exists():
        sys.exit(f"whats-new.txt: there is no wiki page {page}")
    if heading and heading not in re.findall(r"^#+ (.+?) *$", file.read_text("utf-8"), re.M):
        sys.exit(f"whats-new.txt: the wiki page {page} has no heading {heading}")
    anchor = "#" + re.sub(r"[^\w\- ]", "", heading.lower()).replace(" ", "-") if heading else ""
    return f"[{heading or page}]({WIKI}/{file.stem}{anchor})"


notes, page = [], {kind: [] for kind in KINDS}
for line in (ROOT / "whats-new.txt").read_text("utf-8").splitlines():
    note, target = re.fullmatch(r"(.*?)\s*(?:\[\[(.+?)\]\])?\s*", line).groups()
    if not note:
        continue
    notes.append(note)
    kind, _, text = note.partition(": ")
    if kind not in KINDS:
        sys.exit(f"whats-new.txt: start each line with {', '.join(KINDS)}: {note}")
    page[kind].append(f"- {text}" + (f" (wiki: {wiki_link(target)})" if target else ""))
if not notes:
    sys.exit("whats-new.txt is empty")
text = "\n".join([version, str(len(firmware)), hashlib.sha256(firmware).hexdigest(), *notes]) + "\n"
if len(text.encode()) > MAX_TEXT:
    sys.exit("whats-new.txt is too long")
pathlib.Path(sys.argv[2]).write_text(text, "utf-8", newline="\n")
if len(sys.argv) > 4:
    parts = [f"### {kind}\n" + "\n".join(page[kind]) for kind in KINDS if page[kind]]
    parts.append(f"How everything works: [the wiki]({WIKI})")
    pathlib.Path(sys.argv[4]).write_text("\n\n".join(parts) + "\n", "utf-8", newline="\n")
print(text)
