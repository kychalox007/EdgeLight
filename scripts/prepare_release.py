"""Prepare release assets only from the Windows build pinned in dist/release.json."""
import argparse
from pathlib import Path
import hashlib
import io
import json
import re
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = ROOT / "dist" / "EdgeLight-Windows-x64.zip"
MANIFEST = ROOT / "dist" / "release.json"
TAG_PATTERN = re.compile(r"v(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)")
HASH_PATTERN = re.compile(r"[0-9a-f]{64}")
ARCHIVE_NAMES = {"EdgeLight.exe", "README.txt", "LICENSE", "THIRD_PARTY_NOTICES.txt"}
ASSET_NAMES = (
    "EdgeLight.exe", "EdgeLight-Windows-x64.zip", "README.txt",
    "LICENSE.txt", "THIRD_PARTY_NOTICES.txt",
)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", default="v1.1.0", help="Stable release tag, e.g. v1.1.0")
    args = parser.parse_args()
    if TAG_PATTERN.fullmatch(args.tag) is None:
        parser.error("--tag must be a stable version such as v1.1.0")
    try:
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        raise SystemExit(f"Cannot read dist/release.json: {error}") from error
    if not isinstance(manifest, dict) or manifest.get("version") != args.tag[1:]:
        raise SystemExit("Release tag does not match dist/release.json version")
    for name in ("zip_sha256", "exe_sha256"):
        value = manifest.get(name)
        if not isinstance(value, str) or HASH_PATTERN.fullmatch(value) is None:
            raise SystemExit(f"dist/release.json must contain a lowercase SHA256 in {name}")

    archive_bytes = ARCHIVE.read_bytes()
    if digest(archive_bytes) != manifest["zip_sha256"]:
        raise SystemExit("The archive differs from the build pinned in dist/release.json")
    with zipfile.ZipFile(io.BytesIO(archive_bytes)) as archive:
        names = archive.namelist()
        if len(names) != len(ARCHIVE_NAMES) or set(names) != ARCHIVE_NAMES:
            raise SystemExit("Release archive must contain exactly the four expected files")
        if archive.testzip() is not None:
            raise SystemExit("Damaged release archive")
        executable = archive.read("EdgeLight.exe")
        if digest(executable) != manifest["exe_sha256"]:
            raise SystemExit("The executable differs from the build pinned in dist/release.json")
        assets = {
            "EdgeLight.exe": executable,
            ARCHIVE.name: archive_bytes,
            "LICENSE.txt": archive.read("LICENSE"),
            "THIRD_PARTY_NOTICES.txt": archive.read("THIRD_PARTY_NOTICES.txt"),
            "README.txt": (ROOT / "README.md").read_text(encoding="utf-8").encode("utf-8-sig"),
        }

    output = ROOT / "build" / f"release-{args.tag}"
    if output.exists():
        shutil.rmtree(output)
    output.mkdir(parents=True)
    for name, data in assets.items():
        (output / name).write_bytes(data)
    checksums = [f"{digest(assets[name])}  {name}" for name in ASSET_NAMES]
    (output / "SHA256SUMS.txt").write_text(
        "\n".join(checksums) + "\n", encoding="ascii"
    )
    print(f"Prepared {len(ASSET_NAMES) + 1} verified release files for {args.tag} in {output}")


if __name__ == "__main__":
    main()
