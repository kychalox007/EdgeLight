"""Prepare the checked Windows binary for the v1.0.0 GitHub Release."""
from pathlib import Path
import hashlib
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "build" / "release-v1.0.0"
ARCHIVE = ROOT / "dist" / "EdgeLight-Windows-x64.zip"
EXPECTED_ZIP = "36ac760d65f40216dead7c8ccd04a264a8ae582cc2b4cb8a04967fc94557f4b4"
EXPECTED_EXE = "fb956e29e4a41c52d702a40a005577cf9bd43e6168c1f76337bb2564815febce"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    if digest(ARCHIVE.read_bytes()) != EXPECTED_ZIP:
        raise SystemExit("The archive differs from the tested v1.0.0 build")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(ARCHIVE) as archive:
        if archive.testzip() is not None:
            raise SystemExit("Damaged release archive")
        executable = archive.read("EdgeLight.exe")
        if digest(executable) != EXPECTED_EXE:
            raise SystemExit("The executable differs from the tested v1.0.0 build")
        (OUTPUT / "EdgeLight.exe").write_bytes(executable)
        (OUTPUT / "LICENSE.txt").write_bytes(archive.read("LICENSE"))
        (OUTPUT / "THIRD_PARTY_NOTICES.txt").write_bytes(
            archive.read("THIRD_PARTY_NOTICES.txt")
        )
    shutil.copyfile(ARCHIVE, OUTPUT / ARCHIVE.name)
    (OUTPUT / "README.txt").write_text(
        (ROOT / "README.md").read_text(encoding="utf-8"), encoding="utf-8-sig"
    )
    names = [
        "EdgeLight.exe", "EdgeLight-Windows-x64.zip", "README.txt",
        "LICENSE.txt", "THIRD_PARTY_NOTICES.txt",
    ]
    checksums = [f"{digest((OUTPUT / name).read_bytes())}  {name}" for name in names]
    (OUTPUT / "SHA256SUMS.txt").write_text(
        "\n".join(checksums) + "\n", encoding="ascii"
    )
    print(f"Prepared {len(names) + 1} verified release files in {OUTPUT}")


if __name__ == "__main__":
    main()
