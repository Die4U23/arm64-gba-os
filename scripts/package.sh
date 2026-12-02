#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")/.."

case $# in
    0) set -- 学号 姓名 ;;
    2) ;;
    *) echo "用法：$0 [学号 姓名]" >&2; exit 2 ;;
esac

python3 - "$@" <<'PY'
from pathlib import Path
import os
import stat
import sys
import tempfile
import zipfile

student, name = sys.argv[1:]
if any(not value.strip() or any(c in '/\\<>:"|?*' or ord(c) < 32 for c in value)
       for value in (student, name)):
    sys.exit("学号和姓名必须是有效的文件名组成部分。")

files = {Path(p) for p in (
    "README.md", "Makefile", "AGENTS.md", ".gitignore", ".gitattributes",
    "assets/roms/README.md", "assets/music/bgm1.wav", "assets/music/bgm2.wav",
    "third_party/dr_libs/dr_wav.h", "third_party/mgba/LICENSE",
    "third_party/mgba/res/licenses/blip_buf.txt", "third_party/mgba/res/licenses/inih.txt",
    "docs/PRD.md", "docs/report.md", "docs/THIRD_PARTY.md", "docs/AGENT_LOG.md",
    "docs/ENV.md", "scripts/package.sh",
)}
for optional in ("Dockerfile", ".dockerignore", "LICENSE"):
    if Path(optional).is_file():
        files.add(Path(optional))

# Only the two named original recordings are distributable assets. Select
# source formats within their project directories, independent of Git.
sources = {
    "app": {".c", ".h"}, "kernel": {".S", ".c", ".h", ".ld"},
    "tools": {".c", ".py", ".mk"}, "scripts": {".sh"}, "docs": {".md"},
    "third_party/mgba/include": {".h"}, "third_party/mgba/src": {".c", ".h"},
}
excluded_dirs = {"build", "dist", "__pycache__", "tmp", "temp"}
for base, suffixes in sources.items():
    for directory, dirs, names in os.walk(base):
        dirs[:] = [d for d in dirs if not d.startswith(".") and d not in excluded_dirs]
        for filename in names:
            path = Path(directory, filename)
            if not filename.startswith((".", "~")) and path.suffix in suffixes:
                files.add(path)

destination = Path("dist", f"{student}_{name}_Project.zip")
destination.parent.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=destination.parent) as work:
    staged = Path(work, "submission.zip")
    with zipfile.ZipFile(staged, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(files):
            if path.is_symlink() or not path.is_file():
                sys.exit(f"交付文件缺失或不是普通文件：{path}")
            entry = zipfile.ZipInfo.from_file(path, arcname=path.as_posix())
            entry.create_system = 3
            # DrvFS can expose every ordinary file with the same mode.
            mode = 0o755 if path.parts[0] == "scripts" and path.suffix == ".sh" else 0o644
            entry.external_attr = (stat.S_IFREG | mode) << 16
            archive.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    staged.replace(destination)
print(f"{destination}  ({len(files)} files)")
PY
