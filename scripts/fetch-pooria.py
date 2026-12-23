#!/usr/bin/env python3
"""Fetch pinned POORIA repositories into third_party/ (never vendored).

  python3 scripts/fetch-pooria.py             # the language runtime (required)
  python3 scripts/fetch-pooria.py ai vision   # optional integrations and tests

POORIA_HOME=<checkout> uses a local pooria-language tree instead.
"""
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / "third_party"
PINS = {
    "language": "b52ee819d0db11346a1edef8ec707cb721896152",
    "ai": "4210ae644bd83eebb37e0b8420d1058ff3f6da1d",
    "vision": "2cb55c4838b151a675d0e44763e7185e07c27946",
}


def git(dest, *args):
    subprocess.run(["git", *args], cwd=dest, check=True, stdout=subprocess.DEVNULL)


def fetch(name):
    dest, ref = ROOT / f"pooria-{name}", PINS[name]
    stamp = dest / ".fetched"
    local = os.environ.get("POORIA_HOME") if name == "language" else None
    want = f"local:{os.path.abspath(local)}" if local else ref
    if stamp.exists() and stamp.read_text() == want:
        return
    shutil.rmtree(dest, ignore_errors=True)
    if local:
        shutil.copytree(local, dest, ignore=shutil.ignore_patterns(".git", "build", "*.o"))
    else:
        dest.mkdir(parents=True)
        git(dest, "init", "-q")
        git(dest, "fetch", "-q", "--depth", "1", f"https://github.com/xpoorib/pooria-{name}.git", ref)
        git(dest, "checkout", "-q", "--detach", "FETCH_HEAD")
    stamp.write_text(want)
    print(f"fetched pooria-{name} ({want})")


for repo in sys.argv[1:] or ["language"]:
    if repo not in PINS:
        sys.exit(f"unknown repository '{repo}' (choose from {', '.join(PINS)})")
    fetch(repo)
