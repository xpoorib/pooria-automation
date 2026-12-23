#!/usr/bin/env python3
"""Turn visual/editor.html into a POORIA module: embed-page.py IN OUT"""
import sys

text = open(sys.argv[1], encoding="utf-8").read()
for a, b in (("\\", "\\\\"), ('"', '\\"'), ("\n", "\\n")):
    text = text.replace(a, b)
with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as f:
    f.write(f'# Generated from visual/editor.html.\nfunction html() as Text\n  return "{text}".\nend\n')
