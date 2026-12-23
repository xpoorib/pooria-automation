#!/usr/bin/env python3
"""Put the built program, docs and examples into dist/ as one archive."""
import pathlib
import platform
import shutil
import sys

root = pathlib.Path(__file__).resolve().parent.parent
windows = sys.platform == "win32"
system = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")
machine = {"amd64": "x86_64", "aarch64": "arm64"}.get(platform.machine().lower(), platform.machine().lower())
name = f"pooria-automation-{(root / 'VERSION').read_text().strip()}-{system}-{machine}"

dist = root / "dist"
stage = dist / name
shutil.rmtree(stage, ignore_errors=True)
stage.mkdir(parents=True)
shutil.copy2(root / ("pooria-automation.exe" if windows else "pooria-automation"), stage)
for f in ("README.md", "CHANGELOG.md", "LICENSE", "THIRD_PARTY.md"):
    shutil.copy2(root / f, stage)
for d in ("docs", "examples", "visual"):
    shutil.copytree(root / d, stage / d)
shutil.make_archive(str(dist / name), "zip" if windows else "gztar", dist, name)
shutil.rmtree(stage)
print(next(dist.glob(name + ".*")))
