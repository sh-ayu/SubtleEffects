"""Builds release/SubtleEffects-client-windows-x64.zip from bin/SubtleEffects plus docs.

Run after `xmake build -y`. Prints the SHA-256 of the archive.
"""
import hashlib
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
stage = root / "bin" / "SubtleEffects"
out = root / "release" / "SubtleEffects-client-windows-x64.zip"

files = {
    "SubtleEffects.dll": stage / "SubtleEffects.dll",
    "manifest.json": stage / "manifest.json",
    "modmenu.json": root / "modmenu.json",
    "icon.png": root / "assets" / "icon.png",
    "README.md": root / "README.md",
    "README.ja.md": root / "README.ja.md",
    "CHANGELOG.md": root / "CHANGELOG.md",
    "LICENSE": root / "LICENSE",
    "THIRD_PARTY_NOTICES.md": root / "THIRD_PARTY_NOTICES.md",
}
for lic in sorted((root / "licenses").glob("*.txt")):
    files[f"licenses/{lic.name}"] = lic

missing = [str(p) for p in files.values() if not p.is_file()]
if missing:
    sys.exit("missing: " + ", ".join(missing))

out.parent.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as zf:
    for name, src in files.items():
        zf.write(src, f"SubtleEffects/{name}")

digest = hashlib.sha256(out.read_bytes()).hexdigest()
print(f"{out} {out.stat().st_size} bytes")
print(f"sha256 {digest}")
