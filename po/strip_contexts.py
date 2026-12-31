#!/usr/bin/env python3
"""Build a plain (context-free) PO catalog for the GTK frontend.

The existing catalogs came from the Qt app and use msgctxt (e.g.
"CancelDialog|Cancel"). gettext() in the GTK code looks up plain msgids, so
we drop msgctxt and keep the first translation for each msgid. A converted
catalog is generated at build time; the source .po files stay untouched.
"""
import sys


def parse_entries(text):
    entries = []
    block = []
    for line in text.splitlines():
        if line.strip() == "":
            if block:
                entries.append(block)
                block = []
        else:
            block.append(line)
    if block:
        entries.append(block)
    return entries


def strip_context(block):
    out = []
    skipping_continuation = False
    for line in block:
        if line.startswith("msgctxt "):
            skipping_continuation = True
            continue
        if skipping_continuation:
            if line.startswith('"'):
                continue
            skipping_continuation = False
        out.append(line)
    return out


def entry_key(block):
    key_lines = []
    collecting = False
    for line in block:
        if line.startswith("msgid "):
            collecting = True
            key_lines.append(line[6:].strip())
        elif collecting and line.startswith('"'):
            key_lines.append(line.strip())
        elif collecting:
            break
    return "".join(key_lines)


def main():
    if len(sys.argv) != 3:
        sys.stderr.write("usage: strip_contexts.py input.po output.po\n")
        return 2
    with open(sys.argv[1], encoding="utf-8") as f:
        entries = parse_entries(f.read())

    seen = set()
    out_blocks = []
    for block in entries:
        stripped = strip_context(block)
        key = entry_key(stripped)
        if key in seen:
            continue
        seen.add(key)
        out_blocks.append(stripped)

    with open(sys.argv[2], "w", encoding="utf-8") as f:
        for block in out_blocks:
            f.write("\n".join(block))
            f.write("\n\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
